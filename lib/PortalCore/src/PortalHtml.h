// The portal's pages as HTML: the frame around every page, the building blocks of a page (cards, notes, forms,
// fields) and the content of the built-in pages. Everything is written piece by piece through an HtmlWriter, so
// a page never has to fit in memory. The pages use only the style sheet and script below: no inline styles or
// scripts (the portal's content security policy forbids them) and nothing from the internet (the setup access
// point has none).
//
// A new page is put together from the building blocks: see the write...() functions of the built-in pages.
#ifndef PORTAL_HTML_H
#define PORTAL_HTML_H

#include <stddef.h>
#include <stdint.h>

#include "PortalForm.h"

namespace portal {

extern const char kStyleSheet[];  // served as /portal.css
extern const char kScript[];      // served as /portal.js

// Collects HTML in a small buffer and hands it on in pieces.
class HtmlWriter {
 public:
  typedef void (*Sink)(void* context, const char* data, size_t size);

  HtmlWriter(Sink sink, void* context);

  // HTML as it is. Only for markup written in the source code.
  HtmlWriter& raw(const char* html);
  // Text or an attribute value, with & < > " ' escaped. Everything that isn't fixed markup goes through here:
  // settings, Wi-Fi network names, what a form posted.
  HtmlWriter& text(const char* value);
  HtmlWriter& number(long value);
  // Hand on what is still in the buffer. Call once at the end of the page.
  void flush();

 private:
  void put(const char* data, size_t size);

  static const size_t kBufferSize = 512;
  Sink sink_;
  void* context_;
  size_t used_;
  char buffer_[kBufferSize];
};

// ---- The frame of a page

struct NavItem {
  const char* path;
  const char* title;
};

struct Frame {
  const char* device;      // the bridge's host name, in the header
  const char* version;     // of the firmware: in the footer, and in the style sheet's address so a new firmware
                           // isn't shown with the old one's cached style sheet
  const char* title;       // the page's heading
  const NavItem* nav;      // the pages in the menu; none while the portal is locked
  size_t navCount;
  const char* activePath;  // the menu entry to mark; NULL for none
  const char* formToken;   // the session's form token; NULL while locked (then there is no Lock button)
  uint32_t lockSeconds;    // time until the portal locks, for the countdown next to the Lock button
  uint16_t reloadSeconds;  // open the portal again after this long (the bridge is restarting); 0 for never
  const char* reloadUrl;   // ...at this address; NULL for the address the page came from
};

void writePageBegin(HtmlWriter& page, const Frame& frame);
void writePageEnd(HtmlWriter& page, const Frame& frame);

// ---- Building blocks

enum class NoteKind { Info, Good, Warning, Error };
void writeNote(HtmlWriter& page, NoteKind kind, const char* text);

// A box with a heading. intro: a sentence under the heading, NULL for none.
void writeCardBegin(HtmlWriter& page, const char* title, const char* intro);
void writeCardEnd(HtmlWriter& page);

// A form that posts to action. Every form needs the session's form token (see Session::formTokenMatches), which
// it posts as kFieldFormToken.
extern const char kFieldFormToken[];
void writeFormBegin(HtmlWriter& page, const char* action, const char* formToken);
// The form's button, with a hint next to it (NULL for none).
void writeFormEnd(HtmlWriter& page, const char* button, const char* hint);

// A field with its label and help. value: what the input shows (for a Checkbox, kCheckboxOn ticks it). For a
// Password field it is ignored: the page never carries a saved secret (anyone at the unlocked browser could read
// it in the page source). Instead, secretSaved says that one is saved: the field then explains that leaving it
// empty keeps it, and a checkbox named <name>_clear removes it.
void writeField(HtmlWriter& page, const Field& field, const char* value, bool secretSaved);

// A list of label and value pairs.
void writeFactsBegin(HtmlWriter& page);
void writeFact(HtmlWriter& page, const char* label, const char* value);
void writeFactsEnd(HtmlWriter& page);

// ---- The built-in pages

enum class PasswordState {
  NotSet,      // new board, or a board whose earlier firmware had no portal password: an empty password unlocks
  Set,
  Unreadable,  // one is stored, but this board can't read it (see portal::PasswordCheck)
};

extern const char kFieldPassword[];         // "password" of the unlock form and of the new-password fields
extern const char kFieldPasswordRepeat[];
extern const char kFieldPasswordCurrent[];

struct LoginView {
  PasswordState password;
  bool cryptoWorks;        // false: the board's crypto self-test failed, no password can be checked
  bool wrongPassword;      // the password just tried was wrong
  uint32_t waitSeconds;    // too many wrong passwords: time until the next try, 0 for none
  uint32_t unlockMinutes;  // how long the portal stays unlocked without use
};
void writeLogin(HtmlWriter& page, const LoginView& view);

// The fields for a new portal password. askCurrent: also ask for the current one (when changing it).
void writeNewPasswordFields(HtmlWriter& page, bool askCurrent);

extern const char kFieldWifiChoice[];    // "keep", "other" or "ssid:<network name>"
extern const char kFieldWifiSsid[];      // the name typed for "other"
extern const char kFieldWifiPassword[];
extern const char kWifiKeep[];
extern const char kWifiOther[];
extern const char kWifiSsidPrefix[];

struct WifiNetwork {
  char ssid[33];
  int8_t rssi;   // dBm
  bool secured;  // needs a password
};

struct WifiView {
  const char* savedSsid;        // the network the bridge uses now; "" for none
  const WifiNetwork* networks;  // found by the last scan, strongest first
  size_t networkCount;
  bool scanned;                 // a scan was done (so an empty list means none found)
  const char* chosen;           // the posted choice when showing a rejected form again; NULL otherwise
  const char* typedSsid;        // ...and the posted name; NULL otherwise
  const char* scanLink;         // address that shows this page with a fresh scan
};
void writeWifiFields(HtmlWriter& page, const WifiView& view);

// One of the bridge's connections to an MQTT broker.
struct BrokerView {
  const char* title;    // "MQTT broker (unencrypted)"
  bool on;              // the connection is switched on
  const char* server;   // "" when not set
  const char* port;
  bool connected;
  const char* problem;      // why it isn't connected, as far as known; NULL or "" otherwise
  const char* certificate;  // what the broker's certificate is checked against, and until when that is valid;
                            // NULL for a connection without one
  bool certificateWarning;  // ...and it needs attention (it expires soon): then it is also shown at the top
};

// How the portal itself can be reached (see PortalAccess.h).
struct AccessView {
  bool http;                // the portal answers over HTTP; false: HTTP only leads on to HTTPS
  bool https;               // the portal answers over HTTPS
  bool httpsOn;             // HTTPS is switched on in the settings
  const char* fallback;     // why HTTP answers although it is switched off; NULL when it doesn't
  const char* certificate;  // the HTTPS certificate: whose it is and until when it is valid; NULL for none
  const char* certificateProblem;  // a sentence about what needs attention there (it has run out, this board
                                   // can't read it), shown at the top while HTTPS is switched on; NULL for none
};

struct StatusView {
  uint32_t uptimeSeconds;
  uint32_t freeMemory;       // bytes
  bool setupMode;            // the bridge is its own access point, not on a network
  const char* wifiNetwork;   // "" when none
  int wifiSignal;            // dBm
  const char* address;
  const char* hostName;
  const BrokerView* brokers;
  size_t brokerCount;
  const char* panelModel;    // NULL until the panel was seen
  const char* panelFirmware;
  const AccessView* access;  // NULL to leave the portal's own box out
};
void writeStatus(HtmlWriter& page, const StatusView& view);

// A zone in the list of the Zones page: a box that is ticked while the zone is broadcast, the zone's number and
// label, and a list to choose its sensor kind from. Its two fields are named after the zone: "zone3" is posted
// only while the box is ticked, "kind3" always, with the number of the chosen kind. So a form that has "kind3"
// is a form that showed zone 3.
extern const char kFieldZonePrefix[];      // "zone"
extern const char kFieldZoneKindPrefix[];  // "kind"

// The name of a zone's field: the prefix and the zone's number.
void zoneFieldName(char* out, size_t outSize, const char* prefix, int zone);

struct ZoneRow {
  int number;                // the zone's number, from 1
  const char* label;         // its label on the panel; NULL or "" when it isn't known
  bool broadcast;            // the box is ticked
  const char* const* kinds;  // the sensor kinds' names, in the order of their numbers (from 0)
  size_t kindCount;
  size_t kind;               // the chosen one
};
void writeZoneRow(HtmlWriter& page, const ZoneRow& row);

// After a save: what was saved, and that the portal is locked again. restarting: the bridge restarts to use the
// new settings, and the page loads the portal again after a while. reopenUrl: where the portal is from now on,
// when that is no longer the address the page came from (its way in was switched off); NULL otherwise.
void writeSaved(HtmlWriter& page, const char* message, bool restarting, const char* reopenUrl = NULL);

// ---- The HTTPS certificate (Settings page)

// What the form does with the certificate: the list posts one of the values as kFieldCertificateChoice.
enum class CertificateChoice {
  None,  // there is none, and none is asked for
  Keep,  // the saved one stays
  Make,  // the bridge makes a new one, signed by itself
  Own,   // the certificate and key the form brings
};
extern const char kFieldCertificateChoice[];  // "cert"
extern const char kFieldCertificatePem[];     // "cert_pem": the user's own certificate, with those that signed it
extern const char kFieldCertificateKey[];     // "cert_key": its private key

// The posted choice. False when value is none of the list's.
bool parseCertificateChoice(const char* value, CertificateChoice* choice);

struct CertificateView {
  bool saved;               // a certificate is saved
  bool madeByBridge;        // ...and the bridge made it itself; false: it is the user's own
  const char* problem;      // why the saved one can't be used; NULL or "" when it can
  const char* names;        // the names and addresses it is made for; NULL or "" when it names none
  const char* validity;     // from when until when: "2026-12-21 to 2029-03-25"
  const char* fingerprint;  // its SHA-256 fingerprint, as browsers show it
  const char* pem;          // the saved certificate as PEM text, to copy into a file; NULL to leave it out
  const char* cantMake;     // why the bridge can't make a certificate right now; NULL when it can
  bool unencrypted;         // the page was asked for over HTTP: a pasted key crosses the network as plain text
  const char* chosen;       // the posted choice when a rejected form is shown again; NULL otherwise
  const char* typedPem;     // ...and the posted certificate; NULL otherwise. Never the key.
  size_t pemMaxLength;      // longest certificate text
  size_t keyMaxLength;      // longest key text
};

// The certificate's box: what is saved, the list of what to do, and the fields for an own certificate and key.
// The page never carries the saved key, and never sends a typed one back.
void writeCertificateFields(HtmlWriter& page, const CertificateView& view);

}  // namespace portal

#endif
