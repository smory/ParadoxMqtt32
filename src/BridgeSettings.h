// Settings that the portal shows and /config.json keeps: the MQTT brokers with their logins, and how the portal
// itself is reached (HTTP, HTTPS).
//
// The settings are one table, kSettings in BridgeSettings.cpp. Every setting is in a group, and every group on a
// page of the portal, where it is a box of fields. The pages, their fields, the checks of what is entered and
// the saving all follow from the table.
//
// To add a setting: give it a buffer (a char array, like those in Mqtt.cpp) and add one line to kSettings. To
// add a box or a page of settings: add a SettingGroup or a SettingPage and use it in the settings' lines.
// For a page that isn't a list of fields, see PortalPage in Portal.h.
//
// A setting marked as sealed (a login) is never written as plain text: /config.json holds it sealed with the
// board's key (see DeviceCrypto.h and lib/PortalCore/SealedText.h), under the key "<name>_sealed". Only this
// board can read it back. A file written by an earlier firmware has it as plain text under "<name>": that is
// still read, and sealStoredSecrets() rewrites the file.
#ifndef BRIDGE_SETTINGS_H
#define BRIDGE_SETTINGS_H

#include <stddef.h>

#include <PortalForm.h>

// The values the settings are about to get (from a posted form, usually): for saveSettings(), and before that
// for the checks of a page that look at several settings at once.
class NewSettings {
 public:
  virtual ~NewSettings() {}
  // The value the setting will have. Valid as long as this object.
  virtual const char* value(const char* name) const = 0;
  // True for a password that is saved and that the form leaves as it is (its field was left empty).
  virtual bool kept(const char* name) const = 0;
};

// A page of the portal with settings.
struct SettingPage {
  const char* path;   // the page's address, for example "/mqtt". Not one of the portal's own (see Portal.h).
  const char* title;  // menu entry and heading
  // Checks that the checks of the single fields can't do; NULL for none. False: message says what is wrong.
  bool (*check)(const NewSettings& next, char* message, size_t messageSize);
  // True: the first-time setup form (on the setup access point) has the page's settings too. False for what a
  // new board doesn't need to get onto its network and its broker: those settings keep their values there.
  bool onSetupPage;
};

// A group of settings: a box with a heading on its page.
struct SettingGroup {
  const SettingPage* page;
  const char* title;
  const char* intro;  // a sentence under the heading; NULL for none
};

struct BridgeSetting {
  const SettingGroup* group;
  portal::Field field;       // how the portal shows and checks it. field.name is also the key in /config.json:
                             // never rename one, the files on the boards use it.
  const char* defaultValue;  // used until the portal or /config.json sets another value
  char* value;               // the current value: a buffer of field.maxLength + 1 bytes
  bool sealed;               // kept sealed in /config.json (see above). At most portal::kSealedTextMaxLength long.
  const char* usedWith;      // the name of the Checkbox setting that switches on what this setting is for: only
                             // while that one is ticked, field.required counts and certificates must be valid
                             // now. NULL: always.
};

// The settings, their groups and their pages, in the order the portal shows them.
size_t settingCount();
const BridgeSetting& settingAt(size_t index);
size_t settingGroupCount();
const SettingGroup& settingGroupAt(size_t index);
size_t settingPageCount();
const SettingPage& settingPageAt(size_t index);

// The setting with this name, NULL when there is none.
const BridgeSetting* findSetting(const char* name);

// The page with the settings of how the portal is reached, and the names of its two switches. The page isn't
// one of the plain settings pages: the portal shows it together with the HTTPS certificate (see PortalPages.cpp).
const SettingPage& accessSettingPage();
extern const char kSettingPortalHttp[];
extern const char kSettingPortalHttps[];

// Mount SPIFFS (formatted if it can't be mounted; the zone and panel caches and the portal password use it too),
// then give every setting its default, and the value in /config.json where the file has one. Call after
// deviceCryptoBegin(): the sealed settings need the board's key.
void loadSettings();

// Write every setting to /config.json, with the values in `next`. False when the file couldn't be written, or a
// sealed setting couldn't be sealed: then the file is as it was. The old file stays whole until the new one is
// complete.
//
// The settings in use (the buffers) stay as they are, also after a save: the bridge uses the new ones from its
// next start, so restart it. Until then everything goes on with the settings it started with. Otherwise a
// connection that was just switched off could still log in during that moment, with the new login.
bool saveSettings(const NewSettings& next);

// True when /config.json holds a login as plain text, as an earlier firmware wrote it.
bool settingsHavePlainSecrets();
// Rewrite such a file with the logins sealed. False when that didn't work; the file is then as it was.
bool sealStoredSecrets();

// True when /config.json holds a sealed setting that this board can't open (the file comes from another board,
// or the board's key was erased). That setting is empty until it is entered again.
bool settingsHaveUnreadableSecrets();

#endif
