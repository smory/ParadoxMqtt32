#include "BridgeSettings.h"

#include <FS.h>
#include <SPIFFS.h>

#include "Log.h"
#include "Mqtt.h"

static const char* const kConfigFile = "/config.json";

// The settings, in the order the portal shows them. The defaults are in main.h.
static const BridgeSetting kSettings[] = {
  // key            label             default        value               size                        required type             attributes
  {"mqtt_server",   "MQTT server",    mqtt_server,   Mqtt_ServerAddress, sizeof(Mqtt_ServerAddress), true,    SettingText,     NULL},
  {"mqtt_port",     "MQTT port",      mqtt_port,     Mqtt_ServerPort,    sizeof(Mqtt_ServerPort),    true,    SettingText,     NULL},
  {"mqtt_user",     "MQTT user name", mqtt_user,     Mqtt_Username,      sizeof(Mqtt_Username),      false,   SettingText,     NULL},
  {"mqtt_password", "MQTT password",  mqtt_password, Mqtt_Password,      sizeof(Mqtt_Password),      false,   SettingPassword, NULL},
};

size_t settingCount(){
  return sizeof(kSettings) / sizeof(kSettings[0]);
}

const BridgeSetting& settingAt(size_t index){
  return kSettings[index];
}

static void setValue(const BridgeSetting& setting, const char* value){
  strlcpy(setting.value, value, setting.size);
}

void loadSettings(){
  for (const BridgeSetting& setting : kSettings)
  {
    setValue(setting, setting.defaultValue);
  }

  if (!SPIFFS.begin(true))
  {
    trc(F("failed to mount FS"));
    return;
  }
  trc(F("mounted file system"));
  if (!SPIFFS.exists(kConfigFile))
  {
    trc(F("File /config.json doesnt exist"));
    return;
  }
  File file = SPIFFS.open(kConfigFile, "r");
  if (!file)
  {
    return;
  }
  JsonDocument json;
  DeserializationError error = deserializeJson(json, file);
  file.close();
  if (error)
  {
    trc(F("failed to load json config"));
    return;
  }
  for (const BridgeSetting& setting : kSettings)
  {
    // A setting the file doesn't have (or not as text) keeps its default
    const char* value = json[setting.key];
    if (value != NULL)
    {
      setValue(setting, value);
    }
  }
  trc(F("parsed json"));
}

void saveSettings(){
  JsonDocument json;
  for (const BridgeSetting& setting : kSettings)
  {
    json[setting.key] = (const char*)setting.value;
  }
  File file = SPIFFS.open(kConfigFile, "w");
  if (!file)
  {
    trc(F("failed to open config file for writing"));
    return;
  }
  serializeJson(json, file);
  file.close();
}

bool requiredSettingsSet(){
  for (const BridgeSetting& setting : kSettings)
  {
    if (setting.required && setting.value[0] == 0)
    {
      return false;
    }
  }
  return true;
}
