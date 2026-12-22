#include "Zones.h"

#include <FS.h>
#include <SPIFFS.h>

#include "Discovery.h"
#include "Log.h"
#include "Mqtt.h"
#include "PanelCommands.h"
#include "PanelLink.h"
#include "ZoneState.h"

static const char* const kCacheFile = "/zones.json";

paradox::ZoneDefinition zoneDefinitions[paradox::kZoneCount];
static bool known = false;
static bool readThisBoot = false;

bool zoneDefinitionsKnown(){
  return known;
}

static bool validZone(int zone){
  return zone >= 1 && zone <= paradox::kZoneCount;
}

bool zoneInUse(int zone){
  return known && validZone(zone) && zoneDefinitions[zone - 1].type != paradox::kZoneDisabled;
}

int zoneTopicPartition(int zone){
  if (!known || !validZone(zone) || zoneDefinitions[zone - 1].partition == 0)
  {
    return 0;
  }
  return zoneDefinitions[zone - 1].partition - 1;
}

static int enabledZoneCount(){
  int count = 0;
  for (int zone = 0; zone < paradox::kZoneCount; zone++)
  {
    if (zoneDefinitions[zone].type != paradox::kZoneDisabled)
    {
      count++;
    }
  }
  return count;
}

// Cache format: {"zones":[[zone number, type, partition, options], ...]}, enabled zones only.
static void saveZoneDefinitions(){
  JsonDocument json;
  JsonArray zones = json["zones"].to<JsonArray>();
  for (int zone = 0; zone < paradox::kZoneCount; zone++)
  {
    const paradox::ZoneDefinition& d = zoneDefinitions[zone];
    if (d.type == paradox::kZoneDisabled)
    {
      continue;
    }
    JsonArray entry = zones.add<JsonArray>();
    entry.add(zone + 1);
    entry.add(d.type);
    entry.add(d.partition);
    entry.add(d.options);
  }
  File file = SPIFFS.open(kCacheFile, "w");
  if (!file)
  {
    trc(F("Can't write the zone definitions cache"));
    return;
  }
  serializeJson(json, file);
  file.close();
}

void loadZoneDefinitions(){
  memset(zoneDefinitions, 0, sizeof(zoneDefinitions));
  if (!SPIFFS.exists(kCacheFile))
  {
    trc(F("No cached zone definitions"));
    return;
  }
  File file = SPIFFS.open(kCacheFile, "r");
  if (!file)
  {
    return;
  }
  JsonDocument json;
  DeserializationError error = deserializeJson(json, file);
  file.close();
  if (error)
  {
    trc(F("Cached zone definitions can't be read"));
    return;
  }
  for (JsonArray entry : json["zones"].as<JsonArray>())
  {
    int zone = entry[0].as<int>();
    if (zone < 1 || zone > paradox::kZoneCount)
    {
      continue;
    }
    zoneDefinitions[zone - 1].type = entry[1].as<uint8_t>();
    zoneDefinitions[zone - 1].partition = entry[2].as<uint8_t>();
    zoneDefinitions[zone - 1].options = entry[3].as<uint8_t>();
  }
  known = true;
  trc("Cached zone definitions loaded: " + String(enabledZoneCount()) + " zones");
}

void readZoneDefinitionsIfNeeded(bool force){
  if (!PanelConnected || (readThisBoot && !force))
  {
    return;
  }
  // One attempt per boot (or per readzones command), also when it fails.
  readThisBoot = true;

  uint8_t data[paradox::kZoneDefinitionReads * paradox::kMemoryReadSize];
  for (int i = 0; i < paradox::kZoneDefinitionReads; i++)
  {
    PanelReply reply = readMemory(paradox::zoneDefinitionReadAddress(i));
    if (reply == ReplyTimeout)
    {
      sendMQTT(root_topicStatus, "{\"status\":\"No reply to zone definitions read\"}", false);
      return;
    }
    if (reply == ReplyError)
    {
      sendMQTT(root_topicStatus, "{\"status\":\"Panel refused zone definitions read\",\"code\":" + String((byte)inData[2]) + "}", false);
      return;
    }
    memcpy(data + i * paradox::kMemoryReadSize, inData + 4, paradox::kMemoryReadSize);
  }

  paradox::ZoneDefinition read[paradox::kZoneCount];
  paradox::parseZoneDefinitions(data, read);
  bool changed = !known || memcmp(read, zoneDefinitions, sizeof(read)) != 0;
  memcpy(zoneDefinitions, read, sizeof(read));
  known = true;
  if (changed)
  {
    saveZoneDefinitions();
    // Which zones are announced, and their types in the attributes
    publishDiscovery();
    publishZoneTopics();
  }
  sendMQTT(root_topicStatus, "{\"status\":\"Zone definitions read\",\"zones\":" + String(enabledZoneCount()) + "}", false);
}
