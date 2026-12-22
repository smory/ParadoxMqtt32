#include "ZoneConfig.h"

#include <FS.h>
#include <SPIFFS.h>

#include <ParadoxZones.h>

#include "FlashFiles.h"
#include "Log.h"
#include "Zones.h"

static const char* const kConfigFile = "/zoneconfig.json";
// A save writes this file first and renames it, so a power cut during a save leaves the old settings or the new
// ones, never half a file
static const char* const kTempFile = "/zoneconfig.tmp";

static zonecore::Settings settings = zonecore::defaultSettings();

void loadZoneConfig(){
  settings = zonecore::defaultSettings();
  if (!SPIFFS.exists(kConfigFile) && SPIFFS.exists(kTempFile))
  {
    SPIFFS.rename(kTempFile, kConfigFile);  // a save was interrupted after the old file was removed
  }
  if (!SPIFFS.exists(kConfigFile))
  {
    trc(F("No saved zone settings"));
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
    trc(F("Saved zone settings can't be read"));
    return;
  }
  settings = zonecore::settingsFromJson(json);
  trc(F("Saved zone settings loaded"));
}

const zonecore::Settings& zoneConfig(){
  return settings;
}

bool saveZoneConfig(const zonecore::Settings& next){
  JsonDocument json;
  zonecore::settingsToJson(next, json);

  if (!saveJsonFile(kConfigFile, kTempFile, json))
  {
    trc(F("Can't write the zone settings"));
    return false;
  }
  settings = next;
  return true;
}

bool zoneBroadcastEnabled(int zone){
  return zone < 1 || zone > paradox::kZoneCount || settings.broadcast[zone - 1];
}

bool zoneLabelsPublished(){
  return settings.attributes.label;
}

const char* zoneDeviceClass(int zone){
  if (zone < 1 || zone > paradox::kZoneCount)
  {
    return NULL;
  }
  // What the zone type says is known only once the zone definitions are read
  const char* fromZoneType = zoneDefinitionsKnown() ? paradox::zoneDeviceClass(zoneDefinitions[zone - 1].type) : NULL;
  return zonecore::sensorDeviceClass(settings.kind[zone - 1], fromZoneType);
}
