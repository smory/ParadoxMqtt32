// Settings that the portal shows and /config.json keeps (so far the MQTT broker and its login).
//
// The settings are one table, kSettings in BridgeSettings.cpp, in groups. Every group is a page of the portal;
// the page, its fields, the checks of what is entered and the saving all follow from the table.
//
// To add a setting: give it a buffer (a char array, like Mqtt_ServerAddress in Mqtt.cpp) and add one line to
// kSettings. To add a page of settings: add a SettingGroup and use it in the settings' lines.
// For a page that isn't a list of fields, see PortalPage in Portal.h.
#ifndef BRIDGE_SETTINGS_H
#define BRIDGE_SETTINGS_H

#include <stddef.h>

#include <PortalForm.h>

// A group of settings: one page of the portal.
struct SettingGroup {
  const char* path;   // the page's address, for example "/mqtt". Not one of the portal's own (see Portal.h).
  const char* title;  // menu entry and heading
  const char* intro;  // a sentence under the heading; NULL for none
};

struct BridgeSetting {
  const SettingGroup* group;
  portal::Field field;       // how the portal shows and checks it. field.name is also the key in /config.json:
                             // never rename one, the files on the boards use it.
  const char* defaultValue;  // used until the portal or /config.json sets another value
  char* value;               // the current value: a buffer of field.maxLength + 1 bytes
};

// The settings and their groups, in the order the portal shows them.
size_t settingCount();
const BridgeSetting& settingAt(size_t index);
size_t settingGroupCount();
const SettingGroup& settingGroupAt(size_t index);

// Mount SPIFFS (formatted if it can't be mounted; the zone and panel caches and the portal password use it too),
// then give every setting its default, and the value in /config.json where the file has one.
void loadSettings();

// Write every setting to /config.json. False when the file couldn't be written.
bool saveSettings();

// False while a required setting is empty.
bool requiredSettingsSet();

#endif
