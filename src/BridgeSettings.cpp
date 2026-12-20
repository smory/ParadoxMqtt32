#include "BridgeSettings.h"

#include <FS.h>
#include <SPIFFS.h>

#include "Log.h"
#include "Mqtt.h"

static const char* const kConfigFile = "/config.json";

static const SettingGroup kMqtt = {
  "/mqtt", "MQTT",
  "The broker the bridge sends the alarm's messages to. The bridge restarts to use changed settings.",
};

static const SettingGroup* const kGroups[] = {&kMqtt};

// Longest value a buffer holds
#define MAX_LENGTH(buffer) (sizeof(buffer) - 1)

using portal::FieldType;

// The settings, in the order the portal shows them. The defaults are in main.h.
// Each line: group, {name, label, help, type, required, longest value, smallest and largest number}, default, buffer
static const BridgeSetting kSettings[] = {
  {&kMqtt,
   {"mqtt_server", "MQTT server", "Host name or IP address of the broker.", FieldType::Text, true,
    MAX_LENGTH(Mqtt_ServerAddress), 0, 0},
   mqtt_server, Mqtt_ServerAddress},
  {&kMqtt,
   {"mqtt_port", "MQTT port", NULL, FieldType::Number, true, 5, 1, 65535},
   mqtt_port, Mqtt_ServerPort},
  {&kMqtt,
   {"mqtt_user", "MQTT user name", "Leave empty if the broker asks for no login.", FieldType::Text, false,
    MAX_LENGTH(Mqtt_Username), 0, 0},
   mqtt_user, Mqtt_Username},
  {&kMqtt,
   {"mqtt_password", "MQTT password", NULL, FieldType::Password, false, MAX_LENGTH(Mqtt_Password), 0, 0},
   mqtt_password, Mqtt_Password},
};

size_t settingCount(){
  return sizeof(kSettings) / sizeof(kSettings[0]);
}

const BridgeSetting& settingAt(size_t index){
  return kSettings[index];
}

size_t settingGroupCount(){
  return sizeof(kGroups) / sizeof(kGroups[0]);
}

const SettingGroup& settingGroupAt(size_t index){
  return *kGroups[index];
}

static void setValue(const BridgeSetting& setting, const char* value){
  strlcpy(setting.value, value, setting.field.maxLength + 1);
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
    const char* value = json[setting.field.name];
    if (value != NULL)
    {
      setValue(setting, value);
    }
  }
  trc(F("parsed json"));
}

bool saveSettings(){
  JsonDocument json;
  for (const BridgeSetting& setting : kSettings)
  {
    json[setting.field.name] = (const char*)setting.value;
  }
  File file = SPIFFS.open(kConfigFile, "w");
  if (!file)
  {
    trc(F("failed to open config file for writing"));
    return false;
  }
  size_t written = serializeJson(json, file);
  file.close();
  return written > 0;
}

bool requiredSettingsSet(){
  for (const BridgeSetting& setting : kSettings)
  {
    if (setting.field.required && setting.value[0] == 0)
    {
      return false;
    }
  }
  return true;
}
