#include "ZoneConfig.h"

#include <string.h>

#include <ArduinoJson.h>
#include <FS.h>
#include <SPIFFS.h>

#include <ParadoxText.h>   // kLabelUtf8Size
#include <ParadoxZones.h>  // paradox::zoneDeviceClass

#include "Log.h"
#include "Zones.h"

static const char* const kConfigFile = "/zoneconfig.json";

static bool enabled[paradox::kZoneCount];
static uint8_t sensorKind[paradox::kZoneCount];  // zonecfg::SensorKind
static char labels[paradox::kZoneCount][paradox::kLabelUtf8Size];
static hass::ZoneAttributeSelection attributes = {true, true, true};

static bool validZone(int zone){
  return zone >= 1 && zone <= paradox::kZoneCount;
}

static void setDefaults(){
  for (int i = 0; i < paradox::kZoneCount; i++)
  {
    enabled[i] = true;
    sensorKind[i] = (uint8_t)zonecfg::SensorKind::Auto;
    labels[i][0] = 0;
  }
  attributes = {true, true, true};
}

// Format: {"attr":[label,zone_type,zone_type_friendly], "off":[zone, ...], "kind":[[zone, kind], ...]}. Only the
// values that differ from the defaults are stored, so the file stays small (labels aren't stored at all).
bool saveZoneConfig(){
  JsonDocument json;
  JsonArray attr = json["attr"].to<JsonArray>();
  attr.add(attributes.label ? 1 : 0);
  attr.add(attributes.zoneType ? 1 : 0);
  attr.add(attributes.zoneTypeFriendly ? 1 : 0);

  JsonArray off = json["off"].to<JsonArray>();
  JsonArray kinds = json["kind"].to<JsonArray>();
  for (int i = 0; i < paradox::kZoneCount; i++)
  {
    if (!enabled[i])
    {
      off.add(i + 1);
    }
    if (sensorKind[i] != (uint8_t)zonecfg::SensorKind::Auto)
    {
      JsonArray entry = kinds.add<JsonArray>();
      entry.add(i + 1);
      entry.add(sensorKind[i]);
    }
  }

  File file = SPIFFS.open(kConfigFile, "w");
  if (!file)
  {
    trc(F("Can't write the zone config"));
    return false;
  }
  serializeJson(json, file);
  file.close();
  return true;
}

void loadZoneConfig(){
  setDefaults();
  if (!SPIFFS.exists(kConfigFile))
  {
    trc(F("No saved zone config"));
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
    trc(F("Saved zone config can't be read"));
    return;
  }

  JsonArray attr = json["attr"].as<JsonArray>();
  if (attr.size() == 3)
  {
    attributes.label = attr[0].as<int>() != 0;
    attributes.zoneType = attr[1].as<int>() != 0;
    attributes.zoneTypeFriendly = attr[2].as<int>() != 0;
  }
  for (JsonVariant z : json["off"].as<JsonArray>())
  {
    int zone = z.as<int>();
    if (validZone(zone))
    {
      enabled[zone - 1] = false;
    }
  }
  for (JsonArray entry : json["kind"].as<JsonArray>())
  {
    int zone = entry[0].as<int>();
    int kind = entry[1].as<int>();
    if (validZone(zone) && kind >= 0 && kind < (int)zonecfg::SensorKind::Count)
    {
      sensorKind[zone - 1] = (uint8_t)kind;
    }
  }
  trc(F("Saved zone config loaded"));
}

bool zoneBroadcastEnabled(int zone){
  return validZone(zone) && enabled[zone - 1];
}

zonecfg::SensorKind zoneSensorKind(int zone){
  return validZone(zone) ? (zonecfg::SensorKind)sensorKind[zone - 1] : zonecfg::SensorKind::Auto;
}

hass::ZoneAttributeSelection zoneAttributeSelection(){
  return attributes;
}

const char* zoneDeviceClass(int zone){
  if (!validZone(zone))
  {
    return NULL;
  }
  switch ((zonecfg::SensorKind)sensorKind[zone - 1])
  {
    case zonecfg::SensorKind::Motion: return "motion";
    case zonecfg::SensorKind::Door: return "door";
    case zonecfg::SensorKind::Window: return "window";
    case zonecfg::SensorKind::Other: return NULL;
    case zonecfg::SensorKind::Auto:
    default:
      // The zone type's own class, known only once the zone definitions are read
      return zoneDefinitionsKnown() ? paradox::zoneDeviceClass(zoneDefinitions[zone - 1].type) : NULL;
  }
}

const char* zoneLabel(int zone){
  return validZone(zone) ? labels[zone - 1] : "";
}

void noteZoneLabel(int zone, const char* label){
  if (!validZone(zone) || label == NULL || label[0] == 0)
  {
    return;
  }
  strlcpy(labels[zone - 1], label, paradox::kLabelUtf8Size);
}

void setZoneBroadcastEnabled(int zone, bool value){
  if (validZone(zone))
  {
    enabled[zone - 1] = value;
  }
}

void setZoneSensorKind(int zone, zonecfg::SensorKind kind){
  if (validZone(zone) && kind < zonecfg::SensorKind::Count)
  {
    sensorKind[zone - 1] = (uint8_t)kind;
  }
}

void setZoneAttributeSelection(const hass::ZoneAttributeSelection& select){
  attributes = select;
}
