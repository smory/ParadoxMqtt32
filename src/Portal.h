// The web portal: the bridge's settings in a browser, at http://<Hostname>.local or the bridge's address, and at
// http://192.168.4.1 on the setup access point (see NetworkSetup.h). The same portal in both places, and the
// same over HTTP and over HTTPS (https://...; which of the two are on is a setting, see PortalServers.h).
//
// The portal is locked. The portal password unlocks it for one browser, until nothing is asked of it for
// PortalUnlockSeconds, until something is saved, or until Lock is chosen (see PortalAuth.h).
//
// Every request goes through one function, which lets nothing through to a page unless
//   - it is addressed to the bridge itself (see portal::hostMatches),
//   - the browser holds the session of an unlocked portal, unlocked the same way the request comes (over HTTP
//     or over HTTPS, see portal::Session::accepts), and
//   - a posted form carries the session's form token.
// So a page added here needs no checks of its own, and can't forget one.
//
// Paths the portal uses itself: /login, /lock, /portal.css, /portal.js.
//
// Adding a page
//
// - Settings (text, numbers, passwords, checkboxes, certificates): no code here. Add them to the table in
//   BridgeSettings.cpp; a new SettingPage there is a new page.
// - A form of another kind: write its fields as a FormPart and put it on a FormPage:
//
//     class ArmModesPart : public FormPart { ... write(), check(), apply() ... };
//     static ArmModesPart armModesPart;
//     static FormPart* const armModesParts[] = {&armModesPart};
//     static FormPage armModesPage("/arm-modes", "Arm modes", "The arm modes are saved.", armModesParts, 1);
//     ...
//     addPortalPage(&armModesPage);    // in startPortal(), PortalPages.cpp
//
//   The same part can be on several pages: the first-time setup page is made of the parts of other pages.
// - Anything else (a list with its own buttons, several forms): a PortalPage with its own write() and save().
//   Not file uploads as they are: the web server hands over an uploaded file while it still reads the request,
//   before the checks above run. Longer text such as a certificate fits in a normal form field instead.
//
// Pages write HTML with the building blocks in lib/PortalCore/PortalHtml.h, piece by piece, so a page never
// has to fit in memory. Secrets that must be kept on the flash are sealed with deviceCrypto() (DeviceCrypto.h).
#ifndef PORTAL_H
#define PORTAL_H

#include <WebServer.h>

#include <PortalHtml.h>

// A request that the portal let through to a page.
class PortalRequest {
 public:
  PortalRequest(WebServer& server, bool encrypted) : server_(server), encrypted_(encrypted) {}

  // A field of the posted form or of the address (?name=value).
  bool has(const char* name) const;
  // Its value without spaces at the ends; "" when missing.
  String value(const char* name) const;
  // Its value as it was sent, for passwords. Clear it after use: wipeSecret().
  String secret(const char* name) const;

  // True when the request came over HTTPS. Over HTTP, what the browser sends and gets can be read on the network.
  bool encrypted() const { return encrypted_; }

  // For forms the page writes itself: writeFormBegin() needs it.
  const char* formToken() const;
  // For what the functions above don't cover, such as uploads.
  WebServer& server() const { return server_; }

 private:
  WebServer& server_;
  bool encrypted_;
};

// Clear a String that held a password. (The web server's own copy of the request stays in memory until the next
// request: it can't be reached from here.)
void wipeSecret(String& text);

enum class SaveResult {
  Rejected,      // nothing was saved; the message says why
  Saved,
  SavedRestart,  // saved, and the bridge has to restart to use it
};

class PortalPage {
 public:
  virtual ~PortalPage() {}

  virtual const char* path() const = 0;   // "/mqtt"
  virtual const char* title() const = 0;  // menu entry and heading
  // False: the page doesn't exist for now (no menu entry, not reachable).
  virtual bool visible() const { return true; }

  // Write the page's content, between the heading and the footer. showPosted: save() just rejected the form in
  // request, so show what was typed again (never passwords) instead of the saved values.
  virtual void write(portal::HtmlWriter& page, const PortalRequest& request, bool showPosted) = 0;

  // Handle the page's posted form. message gets what to tell the user: why the form was rejected, or what was
  // saved. After Saved or SavedRestart the portal locks and shows the message. Pages without a form keep this.
  virtual SaveResult save(const PortalRequest& request, char* message, size_t messageSize);
};

// A group of fields in a form, with their checks and their storage.
class FormPart {
 public:
  virtual ~FormPart() {}

  // False: the part is left out of the form for now.
  virtual bool shown() const { return true; }
  // Write the fields, usually as one card. showPosted: as for PortalPage::write().
  virtual void write(portal::HtmlWriter& page, const PortalRequest& request, bool showPosted) = 0;
  // Check the posted values without storing anything. False: message says what is wrong.
  virtual bool check(const PortalRequest& request, char* message, size_t messageSize) = 0;
  // Store the posted values, which passed check(). Rejected (with a message) only when storing fails. A part
  // that has more to say about what it saved than the page's own sentence leaves that in message.
  virtual SaveResult apply(const PortalRequest& request, char* message, size_t messageSize) = 0;
};

// A page that is one form made of parts. A save checks every part first and stores only when all are fine.
class FormPage : public PortalPage {
 public:
  // savedMessage: shown after a save. visible: NULL for always.
  FormPage(const char* path, const char* title, const char* savedMessage, FormPart* const* parts, size_t partCount,
           bool (*visible)() = NULL);

  const char* path() const override { return path_; }
  const char* title() const override { return title_; }
  bool visible() const override { return visible_ == NULL || visible_(); }
  void write(portal::HtmlWriter& page, const PortalRequest& request, bool showPosted) override;
  SaveResult save(const PortalRequest& request, char* message, size_t messageSize) override;

 private:
  const char* path_;
  const char* title_;
  const char* savedMessage_;
  FormPart* const* parts_;
  size_t partCount_;
  bool (*visible_)();
};

// Add a page; the menu shows the pages in the order they were added. The page must stay valid. False when there
// are too many pages.
bool addPortalPage(PortalPage* page);

// Attach the portal to a web server (before the server starts). All of the server's requests go to the portal.
// encrypted: the server speaks HTTPS. The portal can be on several servers.
void portalBegin(WebServer& server, bool encrypted);

// Make a web server (HTTP) do nothing but send browsers on to the portal's HTTPS address: for the HTTP port
// while only HTTPS is switched on.
void portalSendOnToHttps(WebServer& server);

// Call from a page's save when, with what is saved, the portal no longer answers the way the request came (a
// form over HTTPS that switches HTTPS off, for example). The page shown after the save then leads to the
// portal's other address. encrypted: that one is HTTPS.
void portalMovesTo(bool encrypted);

// Call often: restarts the bridge a moment after a save that needs it, once the answer is sent.
void portalLoop();

// Time since the last request to the portal (or since portalBegin()).
uint32_t portalIdleMs();

#endif
