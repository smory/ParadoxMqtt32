// Settings that the setup portal shows and /config.json keeps (so far the MQTT broker and its login).
//
// To add a setting: give it a buffer (a char array, like Mqtt_ServerAddress in Mqtt.cpp) and add one line to
// kSettings in BridgeSettings.cpp. The setup portal then has a field for it, /config.json saves it, and the
// buffer holds its value once loadSettings() has run.
#ifndef BRIDGE_SETTINGS_H
#define BRIDGE_SETTINGS_H

#include <stddef.h>

// How the portal shows a setting.
enum SettingType {
  SettingText,
  SettingPassword,  // hidden while typing, with a Show Password checkbox. The portal never shows the saved value.
};

struct BridgeSetting {
  const char* key;              // name in /config.json and in the portal form (letters, digits and _ only).
                                // Never rename one: /config.json files on the boards use it.
  const char* label;            // shown above the portal field
  const char* defaultValue;     // used until the portal or /config.json sets another value
  char* value;                  // the current value: a buffer of size bytes
  size_t size;
  bool required;                // the portal won't save without it, and opens while it is empty
  SettingType type;
  const char* inputAttributes;  // extra attributes for the portal's input field, for example "placeholder='1883'";
                                // NULL for none
};

// The settings, in the order the portal shows them.
size_t settingCount();
const BridgeSetting& settingAt(size_t index);

// Mount SPIFFS (formatted if it can't be mounted; the zone and panel caches use it too), then give every setting
// its default, and the value in /config.json where the file has one.
void loadSettings();

// Write every setting to /config.json.
void saveSettings();

// False while a required setting is empty.
bool requiredSettingsSet();

#endif
