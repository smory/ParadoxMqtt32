#include "PortalHtml.h"

#include <stdio.h>
#include <string.h>

namespace portal {

// Light and dark colours follow the browser's setting. Kept small: the board serves it from flash.
const char kStyleSheet[] = R"css(:root{--bg:#f3f5f8;--card:#fff;--ink:#18202f;--muted:#5b667a;--line:#dce1e9;--accent:#0b63c4;--on-accent:#fff;--good:#1a7f4b;--warn:#a15c00;--bad:#c62828}
@media(prefers-color-scheme:dark){:root{--bg:#0f131a;--card:#1a202b;--ink:#e7ebf2;--muted:#9aa5b8;--line:#2d3647;--accent:#63adff;--on-accent:#06203c;--good:#56d08b;--warn:#e7b24a;--bad:#ff8078}}
*{box-sizing:border-box}
html{-webkit-text-size-adjust:100%}
body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.5 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
a{color:var(--accent)}
.top,nav{padding-left:max(16px,calc(50% - 304px));padding-right:max(16px,calc(50% - 304px));background:var(--card);border-bottom:1px solid var(--line)}
.top{display:flex;align-items:center;justify-content:space-between;gap:12px;padding-top:12px;padding-bottom:12px}
.brand b{display:block;font-size:1.05rem;line-height:1.2}
.brand span,.lock span{color:var(--muted);font-size:.8rem}
.lock{display:flex;align-items:center;gap:10px;margin:0;flex-shrink:0}
nav{display:flex;gap:4px;overflow-x:auto;padding-top:8px;padding-bottom:8px}
nav a{padding:6px 14px;border-radius:999px;color:var(--muted);text-decoration:none;white-space:nowrap;font-weight:600;font-size:.9rem}
nav a.on{background:var(--accent);color:var(--on-accent)}
main,footer{max-width:640px;margin:0 auto;padding:16px}
h1{font-size:1.4rem;margin:8px 0 16px}
.card{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:16px;margin:0 0 16px}
.card h2{font-size:1.05rem;margin:0 0 4px}
.card>p{color:var(--muted);margin:0 0 8px}
.field{display:block;margin:14px 0 0}
.field>span:first-child{display:block;font-weight:600;font-size:.9rem;margin-bottom:4px}
.field small{display:block;color:var(--muted);font-size:.8rem;margin-top:4px}
input,select,textarea{width:100%;min-height:44px;padding:8px 12px;font:inherit;color:inherit;background:var(--bg);border:1px solid var(--line);border-radius:8px}
textarea{display:block;min-height:11em;font:12px/1.4 ui-monospace,Menlo,Consolas,monospace;white-space:pre;overflow:auto;resize:vertical}
input:focus,select:focus,textarea:focus,button:focus-visible{outline:2px solid var(--accent);outline-offset:1px}
.pw{display:flex;gap:8px}
.pw input{flex:1;min-width:0}
.pw button{display:none}
.js .pw button{display:block}
button{min-height:44px;padding:8px 16px;font:inherit;font-weight:600;color:var(--ink);background:var(--card);border:1px solid var(--line);border-radius:8px;cursor:pointer}
button.main{background:var(--accent);border-color:var(--accent);color:var(--on-accent)}
.check{display:flex;align-items:center;gap:8px;margin-top:8px;font-size:.9rem}
.check input{width:20px;min-height:20px;flex-shrink:0}
.field>.check{margin-top:0;font-weight:600}
.zone{display:flex;align-items:center;gap:12px;margin-top:8px;padding-top:8px;border-top:1px solid var(--line)}
.zone .check{flex:1;min-width:0;margin:0;overflow-wrap:anywhere}
.zone select{width:auto;flex-shrink:0}
.actions{display:flex;align-items:center;gap:12px;flex-wrap:wrap;margin:16px 0}
.actions small{color:var(--muted);flex:1 1 200px}
.note{margin:0 0 16px;padding:10px 14px;background:var(--card);border:1px solid var(--line);border-left:4px solid var(--accent);border-radius:8px}
.note.good{border-left-color:var(--good)}
.note.warn{border-left-color:var(--warn)}
.note.bad{border-left-color:var(--bad)}
dl{display:grid;grid-template-columns:minmax(110px,38%) 1fr;gap:6px 12px;margin:10px 0 0}
dt{color:var(--muted)}
dd{margin:0;overflow-wrap:anywhere}
footer{padding-top:0;color:var(--muted);font-size:.8rem}
.field+.note{margin-top:14px}
details{margin-top:14px}
summary{cursor:pointer;font-weight:600;font-size:.9rem}
details textarea{margin-top:8px;color:var(--muted)}
details small{display:block;color:var(--muted);font-size:.8rem;margin-top:4px}
.hide{display:none}
)css";

// Works without it too: the script only adds the Show buttons of password fields, hides the network name field
// until "Another network" is chosen, hides the fields for an own certificate until that is chosen, chooses "let
// the bridge make one" when HTTPS is ticked while there is no certificate (the box is the setting "portal_https"
// of BridgeSettings.cpp), and counts down to the lock.
const char kScript[] = R"js((function(){
var d=document;
d.documentElement.className='js';
d.querySelectorAll('.pw button').forEach(function(b){
b.addEventListener('click',function(){
var i=b.parentNode.querySelector('input'),show=i.type==='password';
i.type=show?'text':'password';
b.textContent=show?'Hide':'Show';
});
});
var net=d.querySelector('select[name=wifi]'),other=d.getElementById('wifi-other');
if(net&&other){
var f=function(){other.className=net.value==='other'?'field':'field hide';};
net.addEventListener('change',f);
f();
}
var cert=d.querySelector('select[name=cert]'),own=d.getElementById('cert-own'),tls=d.querySelector('input[name=portal_https]');
if(cert&&own){
var g=function(){own.className=cert.value==='own'?'':'hide';};
cert.addEventListener('change',g);
g();
if(tls){
tls.addEventListener('change',function(){if(tls.checked&&cert.value==='none'){cert.value='make';}});
}
}
var out=d.getElementById('locks'),left=+d.body.getAttribute('data-lock');
if(out&&left){
var end=Date.now()+left*1000;
var tick=function(){
var s=Math.round((end-Date.now())/1000);
if(s<=0){location.href='/login';return;}
out.textContent='Locks in '+(s>=60?Math.ceil(s/60)+' min':s+' s');
setTimeout(tick,s>=60?10000:1000);
};
tick();
}
})();
)js";

const char kFieldFormToken[] = "token";
const char kFieldPassword[] = "portal_password";
const char kFieldPasswordRepeat[] = "portal_password_repeat";
const char kFieldPasswordCurrent[] = "portal_password_current";
const char kFieldWifiChoice[] = "wifi";
const char kFieldWifiSsid[] = "wifi_ssid";
const char kFieldWifiPassword[] = "wifi_password";
const char kWifiKeep[] = "keep";
const char kWifiOther[] = "other";
const char kWifiSsidPrefix[] = "ssid:";
const char kFieldZonePrefix[] = "zone";
const char kFieldZoneKindPrefix[] = "kind";
const char kFieldCertificateChoice[] = "cert";
const char kFieldCertificatePem[] = "cert_pem";
const char kFieldCertificateKey[] = "cert_key";

// The values of the certificate list, in the order of CertificateChoice
static const char* const kCertificateChoices[] = {"none", "keep", "make", "own"};

// ---- HtmlWriter

HtmlWriter::HtmlWriter(Sink sink, void* context) : sink_(sink), context_(context), used_(0) {}

void HtmlWriter::put(const char* data, size_t size) {
  while (size > 0) {
    if (used_ == kBufferSize) {
      flush();
    }
    size_t part = kBufferSize - used_;
    if (part > size) {
      part = size;
    }
    memcpy(buffer_ + used_, data, part);
    used_ += part;
    data += part;
    size -= part;
  }
}

HtmlWriter& HtmlWriter::raw(const char* html) {
  put(html, strlen(html));
  return *this;
}

HtmlWriter& HtmlWriter::text(const char* value) {
  if (value == NULL) {
    return *this;
  }
  const char* start = value;
  for (const char* at = value;; at++) {
    const char* entity = NULL;
    switch (*at) {
      case '&': entity = "&amp;"; break;
      case '<': entity = "&lt;"; break;
      case '>': entity = "&gt;"; break;
      case '"': entity = "&quot;"; break;
      case '\'': entity = "&#39;"; break;
      default: break;
    }
    if (entity != NULL || *at == 0) {
      put(start, static_cast<size_t>(at - start));
      if (*at == 0) {
        break;
      }
      put(entity, strlen(entity));
      start = at + 1;
    }
  }
  return *this;
}

HtmlWriter& HtmlWriter::number(long value) {
  char digits[16];
  snprintf(digits, sizeof(digits), "%ld", value);
  return raw(digits);
}

void HtmlWriter::flush() {
  if (used_ > 0) {
    sink_(context_, buffer_, used_);
    used_ = 0;
  }
}

// ---- The frame of a page

void writePageBegin(HtmlWriter& page, const Frame& frame) {
  page.raw("<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
           "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">");
  if (frame.reloadSeconds > 0) {
    page.raw("<meta http-equiv=\"refresh\" content=\"").number(frame.reloadSeconds).raw(";url=");
    page.text(frame.reloadUrl != NULL ? frame.reloadUrl : "/").raw("\">");
  }
  page.raw("<title>").text(frame.title).raw(" - ").text(frame.device).raw("</title>");
  page.raw("<link rel=\"stylesheet\" href=\"/portal.css?v=").text(frame.version).raw("\">");
  page.raw("<script src=\"/portal.js?v=").text(frame.version).raw("\" defer></script></head>");
  page.raw("<body data-lock=\"").number(static_cast<long>(frame.lockSeconds)).raw("\">");

  page.raw("<header class=\"top\"><div class=\"brand\"><b>").text(frame.device);
  page.raw("</b><span>Paradox alarm bridge</span></div>");
  if (frame.formToken != NULL) {
    page.raw("<form class=\"lock\" method=\"post\" action=\"/lock\"><input type=\"hidden\" name=\"");
    page.raw(kFieldFormToken).raw("\" value=\"").text(frame.formToken);
    page.raw("\"><span id=\"locks\">Unlocked</span><button>Lock</button></form>");
  }
  page.raw("</header>");

  if (frame.navCount > 0) {
    page.raw("<nav>");
    for (size_t i = 0; i < frame.navCount; i++) {
      bool active = frame.activePath != NULL && strcmp(frame.nav[i].path, frame.activePath) == 0;
      page.raw("<a href=\"").text(frame.nav[i].path).raw(active ? "\" class=\"on\">" : "\">");
      page.text(frame.nav[i].title).raw("</a>");
    }
    page.raw("</nav>");
  }
  page.raw("<main><h1>").text(frame.title).raw("</h1>");
}

void writePageEnd(HtmlWriter& page, const Frame& frame) {
  page.raw("</main><footer>Firmware ").text(frame.version).raw("</footer></body></html>");
}

// ---- Building blocks

void writeNote(HtmlWriter& page, NoteKind kind, const char* text) {
  const char* open = "<p class=\"note\">";
  switch (kind) {
    case NoteKind::Good: open = "<p class=\"note good\">"; break;
    case NoteKind::Warning: open = "<p class=\"note warn\">"; break;
    case NoteKind::Error: open = "<p class=\"note bad\" role=\"alert\">"; break;
    case NoteKind::Info: break;
  }
  page.raw(open).text(text).raw("</p>");
}

void writeCardBegin(HtmlWriter& page, const char* title, const char* intro) {
  page.raw("<section class=\"card\"><h2>").text(title).raw("</h2>");
  if (intro != NULL) {
    page.raw("<p>").text(intro).raw("</p>");
  }
}

void writeCardEnd(HtmlWriter& page) {
  page.raw("</section>");
}

void writeFormBegin(HtmlWriter& page, const char* action, const char* formToken) {
  page.raw("<form method=\"post\" action=\"").text(action).raw("\" autocomplete=\"off\">");
  if (formToken != NULL) {
    page.raw("<input type=\"hidden\" name=\"").raw(kFieldFormToken).raw("\" value=\"").text(formToken).raw("\">");
  }
}

void writeFormEnd(HtmlWriter& page, const char* button, const char* hint) {
  page.raw("<div class=\"actions\"><button class=\"main\">").text(button).raw("</button>");
  if (hint != NULL) {
    page.raw("<small>").text(hint).raw("</small>");
  }
  page.raw("</div></form>");
}

static void writeFieldOpen(HtmlWriter& page, const char* label) {
  page.raw("<label class=\"field\"><span>").text(label).raw("</span>");
}

static void writeFieldClose(HtmlWriter& page, const char* help) {
  if (help != NULL) {
    page.raw("<small>").text(help).raw("</small>");
  }
  page.raw("</label>");
}

// A password input with its Show button (the script makes the button visible and makes it work).
// attributes: further attributes of the input, as markup.
static void writePasswordInput(HtmlWriter& page, const char* name, size_t maxLength, const char* attributes) {
  page.raw("<span class=\"pw\"><input type=\"password\" name=\"").text(name).raw("\" maxlength=\"");
  page.number(static_cast<long>(maxLength)).raw("\" ").raw(attributes);
  page.raw("><button type=\"button\">Show</button></span>");
}

void writeField(HtmlWriter& page, const Field& field, const char* value, bool secretSaved) {
  if (field.type == FieldType::Checkbox) {
    // The label is the text next to the box, not a line above it
    page.raw("<div class=\"field\"><label class=\"check\"><input type=\"checkbox\" name=\"").text(field.name);
    page.raw("\" value=\"").raw(kCheckboxOn).raw(checkboxOn(value) ? "\" checked>" : "\">");
    page.text(field.label).raw("</label>");
    if (field.help != NULL) {
      page.raw("<small>").text(field.help).raw("</small>");
    }
    page.raw("</div>");
    return;
  }
  writeFieldOpen(page, field.label);
  if (field.type == FieldType::Certificates) {
    page.raw("<textarea name=\"").text(field.name).raw("\" maxlength=\"").number(field.maxLength);
    page.raw("\" rows=\"8\" autocapitalize=\"none\" autocorrect=\"off\" spellcheck=\"false\" "
             "placeholder=\"-----BEGIN CERTIFICATE-----\"");
    // A line break right after the tag isn't part of the text: browsers drop it
    page.raw(field.required ? " required>\n" : ">\n").text(value).raw("</textarea>");
    writeFieldClose(page, field.help);
    return;
  }
  if (field.type == FieldType::Password) {
    // Required only while nothing is saved: an empty field keeps the saved value
    const char* attributes = secretSaved ? "autocomplete=\"off\" placeholder=\"Saved: leave empty to keep it\""
                                         : field.required ? "autocomplete=\"off\" required" : "autocomplete=\"off\"";
    writePasswordInput(page, field.name, field.maxLength, attributes);
    writeFieldClose(page, field.help);
    if (secretSaved && !field.required) {
      page.raw("<label class=\"check\"><input type=\"checkbox\" name=\"").text(field.name);
      page.raw("_clear\" value=\"1\">Remove the saved one</label>");
    }
    return;
  }
  page.raw("<input name=\"").text(field.name).raw("\" value=\"").text(value).raw("\"");
  if (field.type == FieldType::Number) {
    page.raw(" type=\"number\" inputmode=\"numeric\" min=\"").number(field.min).raw("\" max=\"").number(field.max);
    page.raw("\"");
  } else {
    page.raw(" maxlength=\"").number(field.maxLength);
    page.raw("\" autocapitalize=\"none\" autocorrect=\"off\" spellcheck=\"false\"");
  }
  page.raw(field.required ? " required>" : ">");
  writeFieldClose(page, field.help);
}

void writeFactsBegin(HtmlWriter& page) {
  page.raw("<dl>");
}

void writeFact(HtmlWriter& page, const char* label, const char* value) {
  page.raw("<dt>").text(label).raw("</dt><dd>").text(value).raw("</dd>");
}

void writeFactsEnd(HtmlWriter& page) {
  page.raw("</dl>");
}

// ---- The built-in pages

void writeLogin(HtmlWriter& page, const LoginView& view) {
  if (!view.cryptoWorks) {
    writeNote(page, NoteKind::Error,
              "The board's crypto self-test failed, so no password can be checked and the portal stays locked. "
              "Flash the firmware again.");
    return;
  }
  if (view.password == PasswordState::Unreadable) {
    writeNote(page, NoteKind::Error,
              "A portal password is saved, but this board can't read it, so the portal stays locked. To start "
              "again, erase the board's flash over USB and set the bridge up as new.");
    return;
  }
  if (view.waitSeconds > 0) {
    char text[96];
    snprintf(text, sizeof(text), "Too many wrong passwords. Try again in %lu s.",
             static_cast<unsigned long>(view.waitSeconds));
    writeNote(page, NoteKind::Warning, text);
    page.raw("<p><a href=\"/login\">Try again</a></p>");
    return;
  }
  if (view.wrongPassword) {
    writeNote(page, NoteKind::Error, "That password isn't right.");
  }
  if (view.password == PasswordState::NotSet) {
    writeNote(page, NoteKind::Info,
              "No portal password is set yet. Leave the field empty and unlock: the first thing to do then is to "
              "set one.");
  }
  writeCardBegin(page, "Portal password", NULL);
  writeFormBegin(page, "/login", NULL);
  writeFieldOpen(page, "Password");
  writePasswordInput(page, kFieldPassword, 64, "autocomplete=\"current-password\" autofocus");
  writeFieldClose(page, NULL);
  char hint[128];
  snprintf(hint, sizeof(hint), "The portal locks again after %lu minutes without use, when you save, or with Lock.",
           static_cast<unsigned long>(view.unlockMinutes));
  writeFormEnd(page, "Unlock", hint);
  writeCardEnd(page);
}

void writeNewPasswordFields(HtmlWriter& page, bool askCurrent) {
  if (askCurrent) {
    writeFieldOpen(page, "Current password");
    writePasswordInput(page, kFieldPasswordCurrent, 64, "autocomplete=\"current-password\" required");
    writeFieldClose(page, NULL);
  }
  writeFieldOpen(page, "New password");
  writePasswordInput(page, kFieldPassword, 64, "autocomplete=\"new-password\" minlength=\"6\" required");
  writeFieldClose(page, "At least 6 characters. It can't be read back: if you lose it, the board has to be erased "
                        "over USB and set up again.");
  writeFieldOpen(page, "New password again");
  writePasswordInput(page, kFieldPasswordRepeat, 64, "autocomplete=\"new-password\" minlength=\"6\" required");
  writeFieldClose(page, NULL);
}

static const char* signalWord(int rssi) {
  if (rssi >= -60) {
    return "strong";
  }
  if (rssi >= -75) {
    return "good";
  }
  return "weak";
}

void writeWifiFields(HtmlWriter& page, const WifiView& view) {
  bool saved = view.savedSsid != NULL && view.savedSsid[0] != 0;
  // What is selected: the posted choice, else the saved network, else the strongest one found
  const char* chosen = view.chosen;
  if (chosen == NULL) {
    chosen = saved ? kWifiKeep : view.networkCount > 0 ? NULL : kWifiOther;
  }

  writeFieldOpen(page, "Wi-Fi network");
  page.raw("<select name=\"").raw(kFieldWifiChoice).raw("\">");
  if (saved) {
    page.raw("<option value=\"").raw(kWifiKeep).raw(chosen != NULL && strcmp(chosen, kWifiKeep) == 0 ? "\" selected>" : "\">");
    page.raw("Keep \"").text(view.savedSsid).raw("\"</option>");
  }
  size_t prefixLength = strlen(kWifiSsidPrefix);
  for (size_t i = 0; i < view.networkCount; i++) {
    const WifiNetwork& network = view.networks[i];
    bool selected = chosen == NULL ? i == 0
                                   : strncmp(chosen, kWifiSsidPrefix, prefixLength) == 0 &&
                                         strcmp(chosen + prefixLength, network.ssid) == 0;
    page.raw("<option value=\"").raw(kWifiSsidPrefix).text(network.ssid).raw(selected ? "\" selected>" : "\">");
    page.text(network.ssid).raw(" (").raw(signalWord(network.rssi)).raw(network.secured ? ")" : ", open)");
    page.raw("</option>");
  }
  page.raw("<option value=\"").raw(kWifiOther);
  page.raw(chosen != NULL && strcmp(chosen, kWifiOther) == 0 ? "\" selected>" : "\">");
  page.raw("Another network...</option></select><small>");
  if (view.scanned && view.networkCount == 0) {
    page.raw("No networks found. ");
  }
  page.raw("<a href=\"").text(view.scanLink).raw("\">Search for networks</a>");
  page.raw(view.scanned ? "" : " (the bridge is off the network for a few seconds meanwhile)");
  page.raw("</small></label>");

  page.raw("<label class=\"field\" id=\"wifi-other\"><span>Network name</span><input name=\"").raw(kFieldWifiSsid);
  page.raw("\" value=\"").text(view.typedSsid).raw("\" maxlength=\"32\" autocapitalize=\"none\" autocorrect=\"off\" "
           "spellcheck=\"false\"><small>Only for \"Another network\".</small></label>");

  writeFieldOpen(page, "Wi-Fi password");
  writePasswordInput(page, kFieldWifiPassword, 64, "autocomplete=\"off\"");
  writeFieldClose(page, saved ? "Not needed to keep the current network. Leave empty for a network without a password."
                              : "Leave empty for a network without a password.");
}

static void formatUptime(uint32_t seconds, char* out, size_t outSize) {
  unsigned long days = seconds / 86400;
  unsigned long hours = seconds % 86400 / 3600;
  unsigned long minutes = seconds % 3600 / 60;
  if (days > 0) {
    snprintf(out, outSize, "%lu d %lu h", days, hours);
  } else if (hours > 0) {
    snprintf(out, outSize, "%lu h %lu min", hours, minutes);
  } else if (minutes > 0) {
    snprintf(out, outSize, "%lu min", minutes);
  } else {
    snprintf(out, outSize, "%lu s", static_cast<unsigned long>(seconds));
  }
}

void writeStatus(HtmlWriter& page, const StatusView& view) {
  char text[288];  // the longest: a server's name (253 characters) with its port
  bool anyBrokerOn = false;
  for (size_t i = 0; i < view.brokerCount; i++) {
    const BrokerView& broker = view.brokers[i];
    if (!broker.on) {
      continue;
    }
    anyBrokerOn = true;
    bool problemKnown = broker.problem != NULL && broker.problem[0] != 0;
    if (!broker.connected && !view.setupMode) {
      snprintf(text, sizeof(text), "%s: not connected. %s", broker.title,
               problemKnown ? broker.problem : "The bridge keeps trying.");
      writeNote(page, NoteKind::Warning, text);
    }
    if (broker.certificateWarning && broker.certificate != NULL) {
      snprintf(text, sizeof(text), "%s: the certificate expires soon. %s.", broker.title, broker.certificate);
      writeNote(page, NoteKind::Warning, text);
    }
  }
  if (!anyBrokerOn) {
    writeNote(page, NoteKind::Warning,
              "No MQTT connection is switched on, so the bridge has nowhere to send the alarm's messages.");
  }
  if (view.access != NULL) {
    const AccessView& access = *view.access;
    if (access.fallback != NULL && access.fallback[0] != 0) {
      writeNote(page, NoteKind::Warning, access.fallback);
    }
    if (access.httpsOn && access.certificateProblem != NULL && access.certificateProblem[0] != 0) {
      writeNote(page, NoteKind::Warning, access.certificateProblem);
    }
  }

  writeCardBegin(page, "Bridge", NULL);
  writeFactsBegin(page);
  formatUptime(view.uptimeSeconds, text, sizeof(text));
  writeFact(page, "Running for", text);
  snprintf(text, sizeof(text), "%lu KB", static_cast<unsigned long>(view.freeMemory / 1024));
  writeFact(page, "Free memory", text);
  writeFactsEnd(page);
  writeCardEnd(page);

  writeCardBegin(page, "Network", NULL);
  writeFactsBegin(page);
  if (view.setupMode) {
    writeFact(page, "Mode", "Setup access point (not on a network)");
    writeFact(page, "Saved network", view.wifiNetwork[0] != 0 ? view.wifiNetwork : "None");
  } else {
    snprintf(text, sizeof(text), "%s (%d dBm)", signalWord(view.wifiSignal), view.wifiSignal);
    writeFact(page, "Wi-Fi network", view.wifiNetwork);
    writeFact(page, "Signal", text);
  }
  writeFact(page, "Address", view.address);
  writeFact(page, "Host name", view.hostName);
  writeFactsEnd(page);
  writeCardEnd(page);

  if (view.access != NULL) {
    const AccessView& access = *view.access;
    bool fallback = access.fallback != NULL && access.fallback[0] != 0;
    writeCardBegin(page, "Portal", NULL);
    writeFactsBegin(page);
    writeFact(page, "HTTP",
              !access.http ? "Only leads on to HTTPS" : fallback ? "On, although switched off" : "On");
    writeFact(page, "HTTPS",
              access.https     ? "On"
              : !access.httpsOn ? "Switched off"
              : view.setupMode  ? "Not on the setup access point"
                                : "Not running");
    if (access.certificate != NULL && access.certificate[0] != 0) {
      writeFact(page, "Certificate", access.certificate);
    }
    writeFactsEnd(page);
    writeCardEnd(page);
  }

  for (size_t i = 0; i < view.brokerCount; i++) {
    const BrokerView& broker = view.brokers[i];
    writeCardBegin(page, broker.title, NULL);
    writeFactsBegin(page);
    if (!broker.on) {
      writeFact(page, "State", "Switched off");
    } else {
      bool serverSet = broker.server != NULL && broker.server[0] != 0;
      if (serverSet) {
        snprintf(text, sizeof(text), "%s:%s", broker.server, broker.port);
      }
      writeFact(page, "Server", serverSet ? text : "Not set");
      writeFact(page, "State", broker.connected ? "Connected" : "Not connected");
      if (broker.certificate != NULL) {
        writeFact(page, "Certificate", broker.certificate);
      }
    }
    writeFactsEnd(page);
    writeCardEnd(page);
  }

  writeCardBegin(page, "Alarm panel", NULL);
  writeFactsBegin(page);
  if (view.panelModel != NULL) {
    writeFact(page, "Model", view.panelModel);
    writeFact(page, "Firmware", view.panelFirmware);
  } else {
    writeFact(page, "Model", "Not known yet (the bridge learns it with the first command)");
  }
  writeFactsEnd(page);
  writeCardEnd(page);
}

void zoneFieldName(char* out, size_t outSize, const char* prefix, int zone) {
  snprintf(out, outSize, "%s%d", prefix, zone);
}

void writeZoneRow(HtmlWriter& page, const ZoneRow& row) {
  page.raw("<div class=\"zone\"><label class=\"check\"><input type=\"checkbox\" name=\"").raw(kFieldZonePrefix);
  page.number(row.number).raw("\" value=\"").raw(kCheckboxOn).raw(row.broadcast ? "\" checked>" : "\">");
  page.raw("<span><b>Zone ").number(row.number).raw("</b>");
  if (row.label != NULL && row.label[0] != 0) {
    page.raw(" ").text(row.label);
  }
  page.raw("</span></label><select name=\"").raw(kFieldZoneKindPrefix).number(row.number);
  page.raw("\" aria-label=\"Sensor kind of zone ").number(row.number).raw("\">");
  for (size_t i = 0; i < row.kindCount; i++) {
    page.raw("<option value=\"").number(static_cast<long>(i)).raw(i == row.kind ? "\" selected>" : "\">");
    page.text(row.kinds[i]).raw("</option>");
  }
  page.raw("</select></div>");
}

void writeSaved(HtmlWriter& page, const char* message, bool restarting, const char* reopenUrl) {
  writeNote(page, NoteKind::Good, message);
  if (restarting) {
    writeNote(page, NoteKind::Info,
              "The bridge is restarting to use the new settings. This page opens the portal again in a moment. If "
              "the Wi-Fi network was changed, find the bridge on that network; if it can't join, its setup access "
              "point comes back.");
  }
  if (reopenUrl != NULL && reopenUrl[0] != 0) {
    page.raw("<p>The portal is locked again. From now on it is at <a href=\"").text(reopenUrl).raw("\">");
    page.text(reopenUrl).raw("</a>.</p>");
    return;
  }
  page.raw("<p>The portal is locked again. <a href=\"/login\">Unlock</a></p>");
}

// ---- The HTTPS certificate

bool parseCertificateChoice(const char* value, CertificateChoice* choice) {
  for (size_t i = 0; value != NULL && i < sizeof(kCertificateChoices) / sizeof(kCertificateChoices[0]); i++) {
    if (strcmp(value, kCertificateChoices[i]) == 0) {
      *choice = static_cast<CertificateChoice>(i);
      return true;
    }
  }
  return false;
}

static void writeChoice(HtmlWriter& page, CertificateChoice choice, CertificateChoice chosen, const char* label) {
  page.raw("<option value=\"").raw(kCertificateChoices[static_cast<size_t>(choice)]);
  page.raw(choice == chosen ? "\" selected>" : "\">").raw(label).raw("</option>");
}

static bool hasText(const char* text) {
  return text != NULL && text[0] != 0;
}

void writeCertificateFields(HtmlWriter& page, const CertificateView& view) {
  if (view.saved && hasText(view.problem)) {
    writeNote(page, NoteKind::Warning, view.problem);
  }
  writeFactsBegin(page);
  if (!view.saved) {
    writeFact(page, "In use", "None yet");
  } else {
    writeFact(page, "In use", view.madeByBridge ? "Made by the bridge (signed by itself)" : "Your own");
    if (hasText(view.validity)) {
      writeFact(page, "Made for",
                hasText(view.names) ? view.names : "No name or address: browsers warn about every one");
      writeFact(page, "Valid", view.validity);
    }
    if (hasText(view.fingerprint)) {
      writeFact(page, "SHA-256 fingerprint", view.fingerprint);
    }
  }
  writeFactsEnd(page);
  if (view.saved && hasText(view.pem)) {
    // A line break right after the tag isn't part of the text: browsers drop it
    page.raw("<details><summary>Show the certificate</summary><textarea readonly rows=\"8\" "
             "aria-label=\"The certificate as PEM text\">\n");
    page.text(view.pem).raw("</textarea><small>It isn't secret. Saved as a file ending in .crt, it can be added "
                            "to the certificates a computer trusts. Phones take only a certificate "
                            "authority's.</small></details>");
  }

  // What the list shows as chosen: the posted choice, else what leaves everything as it is
  CertificateChoice chosen = view.saved ? CertificateChoice::Keep : CertificateChoice::None;
  CertificateChoice posted;
  if (parseCertificateChoice(view.chosen, &posted) &&
      posted != (view.saved ? CertificateChoice::None : CertificateChoice::Keep)) {
    chosen = posted;
  }
  writeFieldOpen(page, "Certificate to use");
  page.raw("<select name=\"").raw(kFieldCertificateChoice).raw("\">");
  if (view.saved) {
    writeChoice(page, CertificateChoice::Keep, chosen, "Keep this one");
    writeChoice(page, CertificateChoice::Make, chosen, "A new one made by the bridge");
  } else {
    writeChoice(page, CertificateChoice::None, chosen, "None");
    writeChoice(page, CertificateChoice::Make, chosen, "One made by the bridge");
  }
  writeChoice(page, CertificateChoice::Own, chosen, "My own certificate and key");
  page.raw("</select><small>A certificate the bridge makes is signed by nobody but itself, so a browser warns "
           "about it until you tell it to trust this one: compare the fingerprint it shows with the one above. A "
           "certificate from your own certificate authority, which your devices trust, gives no warning.");
  if (hasText(view.cantMake)) {
    page.raw(" ").text(view.cantMake);
  }
  page.raw("</small></label>");

  page.raw("<div id=\"cert-own\">");
  writeFieldOpen(page, "Your certificate");
  page.raw("<textarea name=\"").raw(kFieldCertificatePem).raw("\" maxlength=\"");
  page.number(static_cast<long>(view.pemMaxLength));
  page.raw("\" rows=\"8\" autocapitalize=\"none\" autocorrect=\"off\" spellcheck=\"false\" "
           "placeholder=\"-----BEGIN CERTIFICATE-----\">\n");
  page.text(view.typedPem).raw("</textarea>");
  writeFieldClose(page, "Only for \"My own certificate and key\". PEM text: the certificate made for this bridge "
                        "first, then the certificates of the authorities that signed it, if there are any "
                        "between it and the one your devices trust.");
  if (view.unencrypted) {
    writeNote(page, NoteKind::Warning,
              "This page came over HTTP, so a key pasted here crosses your network unencrypted. Safer: let the "
              "bridge make a certificate first, open the portal at its https:// address, and bring your own "
              "certificate and key from there.");
  }
  writeFieldOpen(page, "Its private key");
  page.raw("<textarea name=\"").raw(kFieldCertificateKey).raw("\" maxlength=\"");
  page.number(static_cast<long>(view.keyMaxLength));
  page.raw("\" rows=\"6\" autocomplete=\"off\" autocapitalize=\"none\" autocorrect=\"off\" "
           "spellcheck=\"false\" placeholder=\"-----BEGIN PRIVATE KEY-----\"></textarea>");
  writeFieldClose(page, "PEM text without a passphrase: an RSA key of 2048 or 3072 bits, or an elliptic-curve key "
                        "(P-256 or P-384). The bridge keeps it sealed on this board and never shows it again.");
  page.raw("</div>");
}

}  // namespace portal
