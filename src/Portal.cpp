#include "Portal.h"

#include <WiFi.h>

#include <PortalAccess.h>
#include <PortalHttp.h>
#include <PortalText.h>

#include "DeviceCrypto.h"
#include "PortalAuth.h"
#include "PortalCertificate.h"
#include "WifiLink.h"
#include "main.h"

static const size_t kMaxPages = 12;
// The session ID's cookie. Two names, because a browser doesn't let a page that came over HTTP replace a cookie
// that is for HTTPS only: with one name, unlocking over HTTP would fail after an unlock over HTTPS. The prefix
// of the second is one browsers know: they take such a cookie only over HTTPS and only as one for HTTPS.
static const char kSessionCookie[] = "sid";
static const char kSecureSessionCookie[] = "__Secure-sid";
// Between the answer to a save and the restart, so the answer reaches the browser
static const uint32_t kRestartDelayMs = 1500;
// After a save with a restart, the page opens the portal again this much later
static const uint16_t kReloadSeconds = 20;

// The pages load only the portal's own style sheet and script, post forms only to the portal, and can't be shown
// inside another site's page.
static const char kContentSecurityPolicy[] =
    "default-src 'none'; style-src 'self'; script-src 'self'; form-action 'self'; base-uri 'none'; "
    "frame-ancestors 'none'";

// The server whose request is being handled, and whether that one speaks HTTPS. The servers take turns (all
// from the main loop), so there is one request at a time.
static WebServer* web = NULL;
static bool encrypted = false;
// Where the page after a save leads, when not back to where the form came from (see portalMovesTo())
static char movedTo[96] = "";
static PortalPage* pages[kMaxPages];
static size_t pageCount = 0;
static uint32_t lastRequestAt = 0;
static bool restartPending = false;
static uint32_t restartRequestedAt = 0;

// ---- PortalRequest, PortalPage, FormPage

bool PortalRequest::has(const char* name) const {
  return server_.hasArg(name);
}

String PortalRequest::value(const char* name) const {
  String text = server_.arg(name);
  text.trim();
  return text;
}

String PortalRequest::secret(const char* name) const {
  return server_.arg(name);
}

const char* PortalRequest::formToken() const {
  return portalSession().formToken();
}

void wipeSecret(String& text){
  portal::wipe(text.begin(), text.length());
}

SaveResult PortalPage::save(const PortalRequest& request, char* message, size_t messageSize){
  strlcpy(message, "This page has nothing to save.", messageSize);
  return SaveResult::Rejected;
}

FormPage::FormPage(const char* path, const char* title, const char* savedMessage, FormPart* const* parts,
                   size_t partCount, bool (*visible)())
    : path_(path), title_(title), savedMessage_(savedMessage), parts_(parts), partCount_(partCount), visible_(visible) {}

void FormPage::write(portal::HtmlWriter& page, const PortalRequest& request, bool showPosted){
  portal::writeFormBegin(page, path_, request.formToken());
  for (size_t i = 0; i < partCount_; i++)
  {
    if (parts_[i]->shown())
    {
      parts_[i]->write(page, request, showPosted);
    }
  }
  portal::writeFormEnd(page, "Save", "Saving locks the portal again.");
}

SaveResult FormPage::save(const PortalRequest& request, char* message, size_t messageSize){
  if (messageSize > 0)
  {
    message[0] = 0;
  }
  // Everything is checked before anything is stored, so a form is saved whole or not at all
  for (size_t i = 0; i < partCount_; i++)
  {
    if (parts_[i]->shown() && !parts_[i]->check(request, message, messageSize))
    {
      return SaveResult::Rejected;
    }
  }
  bool restart = false;
  for (size_t i = 0; i < partCount_; i++)
  {
    if (!parts_[i]->shown())
    {
      continue;
    }
    SaveResult result = parts_[i]->apply(request, message, messageSize);
    if (result == SaveResult::Rejected)
    {
      return SaveResult::Rejected;
    }
    restart = restart || result == SaveResult::SavedRestart;
  }
  // Unless a part had more to say about what it saved
  if (message[0] == 0)
  {
    strlcpy(message, savedMessage_, messageSize);
  }
  return restart ? SaveResult::SavedRestart : SaveResult::Saved;
}

bool addPortalPage(PortalPage* page){
  if (pageCount == kMaxPages || page == NULL)
  {
    return false;
  }
  pages[pageCount++] = page;
  return true;
}

// ---- Answers

static void sendPiece(void* context, const char* data, size_t size){
  web->sendContent(data, size);
}

// Start an HTML answer that is sent in pieces. Headers for it (a cookie) must be set before.
static void beginPage(int code){
  web->sendHeader("Cache-Control", "no-store");
  web->sendHeader("Content-Security-Policy", kContentSecurityPolicy);
  web->sendHeader("X-Content-Type-Options", "nosniff");
  web->sendHeader("X-Frame-Options", "DENY");
  web->sendHeader("Referrer-Policy", "no-referrer");
  web->setContentLength(CONTENT_LENGTH_UNKNOWN);
  web->send(code, "text/html; charset=utf-8", "");
}

static void endPage(portal::HtmlWriter& page){
  page.flush();
  web->sendContent("", 0);
}

static void redirect(const char* location){
  web->sendHeader("Location", location);
  web->sendHeader("Cache-Control", "no-store");
  web->send(303, "text/plain", "");
}

static void sendAsset(const char* type, const char* content){
  web->sendHeader("Cache-Control", "max-age=600");
  web->sendHeader("X-Content-Type-Options", "nosniff");
  web->send_P(200, type, content);
}

static const char* sessionCookieName(){
  return encrypted ? kSecureSessionCookie : kSessionCookie;
}

// The browser keeps the session ID in a cookie that scripts can't read and that isn't sent with requests coming
// from other sites. One set over HTTPS is also never sent over HTTP. id NULL: remove it.
static void setSessionCookie(const char* id){
  char cookie[112];
  const char* secure = encrypted ? "; Secure" : "";
  if (id != NULL)
  {
    snprintf(cookie, sizeof(cookie), "%s=%s; Path=/; HttpOnly; SameSite=Strict%s", sessionCookieName(), id, secure);
  }
  else
  {
    snprintf(cookie, sizeof(cookie), "%s=; Path=/; Max-Age=0; HttpOnly; SameSite=Strict%s", sessionCookieName(),
             secure);
  }
  web->sendHeader("Set-Cookie", cookie);
}

// The frame of a page that is shown while the portal is locked: no menu, no Lock button.
static portal::Frame lockedFrame(const char* title){
  portal::Frame frame = {Hostname, firmware, title, NULL, 0, NULL, NULL, 0, 0};
  return frame;
}

static void sendMessage(int code, const char* title, portal::NoteKind kind, const char* text){
  portal::Frame frame = lockedFrame(title);
  beginPage(code);
  portal::HtmlWriter html(sendPiece, NULL);
  portal::writePageBegin(html, frame);
  portal::writeNote(html, kind, text);
  html.raw("<p><a href=\"/\">Open the portal</a></p>");
  portal::writePageEnd(html, frame);
  endPage(html);
}

static void sendLogin(bool wrongPassword){
  uint32_t waitMs = portalSession().loginWaitMs(millis());
  portal::LoginView view = {portalPasswordState(), deviceCryptoWorks(), wrongPassword, (waitMs + 999) / 1000,
                            PortalUnlockSeconds / 60};
  portal::Frame frame = lockedFrame("Unlock the portal");
  beginPage(200);
  portal::HtmlWriter html(sendPiece, NULL);
  portal::writePageBegin(html, frame);
  portal::writeLogin(html, view);
  portal::writePageEnd(html, frame);
  endPage(html);
}

static void sendPage(PortalPage& page, const PortalRequest& request, const char* error, bool showPosted){
  // Until a portal password is set, there is only the page that sets it: no menu
  portal::NavItem nav[kMaxPages];
  size_t navCount = 0;
  if (portalPasswordState() == portal::PasswordState::Set)
  {
    for (size_t i = 0; i < pageCount; i++)
    {
      if (pages[i]->visible())
      {
        nav[navCount].path = pages[i]->path();
        nav[navCount].title = pages[i]->title();
        navCount++;
      }
    }
  }
  portal::Session& session = portalSession();
  portal::Frame frame = {Hostname, firmware, page.title(), nav, navCount, page.path(), session.formToken(),
                         session.remainingMs(millis()) / 1000, 0};
  beginPage(200);
  portal::HtmlWriter html(sendPiece, NULL);
  portal::writePageBegin(html, frame);
  if (error != NULL && error[0] != 0)
  {
    portal::writeNote(html, portal::NoteKind::Error, error);
  }
  page.write(html, request, showPosted);
  portal::writePageEnd(html, frame);
  endPage(html);
}

static void sendSaved(const char* message, bool restarting){
  const char* reopenUrl = movedTo[0] != 0 ? movedTo : NULL;
  portal::Frame frame = lockedFrame("Saved");
  frame.reloadSeconds = restarting ? kReloadSeconds : 0;
  frame.reloadUrl = reopenUrl;
  setSessionCookie(NULL);
  beginPage(200);
  portal::HtmlWriter html(sendPiece, NULL);
  portal::writePageBegin(html, frame);
  portal::writeSaved(html, message, restarting, reopenUrl);
  portal::writePageEnd(html, frame);
  endPage(html);
}

// ---- Requests

// See portal::hostMatches(). The bridge's names are its host name, with and without ".local", its addresses,
// and the DNS names of its HTTPS certificate: an own certificate may be made for a name that only the user's
// network gives the bridge. Sent on to the bridge's address instead, a browser would refuse that certificate,
// which doesn't have the address.
static bool addressedToBridge(){
  String station = WiFi.localIP().toString();
  String accessPoint = WiFi.softAPIP().toString();
  const char* const hosts[] = {
    Hostname,
    Hostname ".local",
    WiFi.status() == WL_CONNECTED ? station.c_str() : "",
    inSetupMode() ? accessPoint.c_str() : "",
  };
  String host = web->hostHeader();
  if (portal::hostMatches(host.c_str(), hosts, sizeof(hosts) / sizeof(hosts[0])))
  {
    return true;
  }
  TlsIdentity* certificate = portalIdentity();
  return certificate != NULL && certificate->madeFor(host.c_str());
}

// To the portal at the address the request came in on.
static void redirectToBridge(){
  String location = String(encrypted ? "https://" : "http://") + web->client().localIP().toString() + "/";
  redirect(location.c_str());
}

// True when the browser holds the session of the unlocked portal, unlocked the way this request came.
static bool unlockedForBrowser(){
  char id[portal::kTokenLength + 1];
  String cookies = web->header("Cookie");
  return portal::cookieValue(cookies.c_str(), sessionCookieName(), id, sizeof(id)) &&
         portalSession().accepts(id, millis(), encrypted);
}

// Where an unlocked browser starts
static const char* homePath(){
  return inSetupMode() ? "/setup" : "/";
}

static PortalPage* findPage(const char* path){
  for (size_t i = 0; i < pageCount; i++)
  {
    if (pages[i]->visible() && strcmp(pages[i]->path(), path) == 0)
    {
      return pages[i];
    }
  }
  return NULL;
}

static void handleLogin(bool posted){
  if (!posted)
  {
    if (unlockedForBrowser())
    {
      redirect(homePath());
    }
    else
    {
      sendLogin(false);
    }
    return;
  }
  String password = web->arg(portal::kFieldPassword);
  PasswordResult result = unlockPortal(password.c_str(), encrypted);
  wipeSecret(password);
  if (result == PasswordResult::Right)
  {
    setSessionCookie(portalSession().id());
    redirect(homePath());
    return;
  }
  sendLogin(result == PasswordResult::Wrong);
}

static void handleSave(PortalPage& page, const PortalRequest& request){
  char message[160] = "";
  movedTo[0] = 0;
  SaveResult result = page.save(request, message, sizeof(message));
  if (result == SaveResult::Rejected)
  {
    sendPage(page, request, message, true);
    return;
  }
  portalSession().lock();
  if (result == SaveResult::SavedRestart)
  {
    restartPending = true;
    restartRequestedAt = millis();
  }
  sendSaved(message, result == SaveResult::SavedRestart);
}

// Every request to the web server comes here.
static void handleRequest(){
  if (!addressedToBridge())
  {
    redirectToBridge();
    return;
  }
  lastRequestAt = millis();

  HTTPMethod method = web->method();
  if (method != HTTP_GET && method != HTTP_POST)
  {
    web->send(405, "text/plain", "Method not allowed");
    return;
  }
  bool posted = method == HTTP_POST;
  String path = web->uri();

  // Open to everyone: the style sheet, the script and the unlock page
  if (!posted && path == "/portal.css")
  {
    sendAsset("text/css", portal::kStyleSheet);
    return;
  }
  if (!posted && path == "/portal.js")
  {
    sendAsset("text/javascript", portal::kScript);
    return;
  }
  if (path == "/favicon.ico")
  {
    web->send(404, "text/plain", "");  // browsers ask for it with every page
    return;
  }
  if (path == "/login")
  {
    handleLogin(posted);
    return;
  }

  // Everything else: only for the browser that unlocked the portal, and forms only with its token
  if (!unlockedForBrowser())
  {
    redirect("/login");
    return;
  }
  if (posted && !portalSession().formTokenMatches(web->arg(portal::kFieldFormToken).c_str()))
  {
    sendMessage(403, "Not accepted", portal::NoteKind::Error,
                "The form didn't come from this portal's page, or the page was too old. Open the page again.");
    return;
  }
  if (posted && path == "/lock")
  {
    portalSession().lock();
    setSessionCookie(NULL);
    redirect("/login");
    return;
  }

  // Without a portal password, nothing else can be done before one is set
  PortalPage* page = findPage(path.c_str());
  if (portalPasswordState() == portal::PasswordState::NotSet)
  {
    const char* passwordPath = inSetupMode() ? "/setup" : "/password";
    if (path != passwordPath)
    {
      redirect(passwordPath);
      return;
    }
  }
  if (page == NULL)
  {
    sendMessage(404, "Not found", portal::NoteKind::Warning, "The portal has no such page.");
    return;
  }

  PortalRequest request(*web, encrypted);
  if (posted)
  {
    handleSave(*page, request);
  }
  else
  {
    sendPage(*page, request, NULL, false);
  }
}

void portalBegin(WebServer& server, bool isEncrypted){
  static const char* headers[] = {"Cookie"};
  server.collectHeaders(headers, 1);
  server.onNotFound([&server, isEncrypted]() {
    web = &server;
    encrypted = isEncrypted;
    handleRequest();
  });
  lastRequestAt = millis();
}

// A request over HTTP while only HTTPS is on: to the same page over HTTPS, at the name the browser used when
// that is one of the bridge's, else at the bridge's address. Nothing of the portal is answered here.
static void sendOnToHttps(){
  char location[128];
  String host = addressedToBridge() ? web->hostHeader() : web->client().localIP().toString();
  // A path too long for the answer: to the portal's first page
  if (!portal::portalLocation(true, host.c_str(), web->uri().c_str(), location, sizeof(location)) &&
      !portal::portalLocation(true, host.c_str(), "/", location, sizeof(location)))
  {
    web->send(404, "text/plain", "");
    return;
  }
  redirect(location);
}

void portalSendOnToHttps(WebServer& server){
  server.onNotFound([&server]() {
    web = &server;
    encrypted = false;
    sendOnToHttps();
  });
}

void portalMovesTo(bool toEncrypted){
  if (web == NULL || !portal::portalLocation(toEncrypted, web->hostHeader().c_str(), "/", movedTo, sizeof(movedTo)))
  {
    movedTo[0] = 0;
  }
}

void portalLoop(){
  if (restartPending && millis() - restartRequestedAt >= kRestartDelayMs)
  {
    writeWifiNetworkForNextStart();
    delay(200);
    ESP.restart();
  }
  // The list of networks found is only needed while someone works with the portal (on the setup access point it
  // is made once, at the start)
  if (!inSetupMode() && !portalSession().unlocked(millis()))
  {
    forgetWifiNetworksFound();
  }
}

uint32_t portalIdleMs(){
  return millis() - lastRequestAt;
}
