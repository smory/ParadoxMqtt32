#include "ZoneState.h"

#include <FS.h>
#include <SPIFFS.h>

#include <HassDiscovery.h>
#include <ParadoxZones.h>
#include <ZoneLabels.h>

#include "Log.h"
#include "Mqtt.h"
#include "ZoneConfig.h"
#include "Zones.h"

static const char* const kLabelsFile = "/zonelabels.json";

// What the zone's last event since the start said. The panel tells only when a zone opens or closes, so a zone
// that hasn't moved since the start isn't known.
enum class Seen : uint8_t { NotYet, Closed, Open };
static Seen lastSeen[paradox::kZoneCount];

static zonecore::Labels labels;
static bool labelsToSave = false;

// Hash of the attributes last published per zone (0 = none since the start), so that an event publishes them
// only when they changed
static uint32_t publishedAttributes[paradox::kZoneCount];

static bool validZone(int zone){
  return zone >= 1 && zone <= paradox::kZoneCount;
}

void loadZoneLabels(){
  zonecore::clearLabels(labels);
  if (!SPIFFS.exists(kLabelsFile))
  {
    return;
  }
  File file = SPIFFS.open(kLabelsFile, "r");
  if (!file)
  {
    return;
  }
  JsonDocument json;
  DeserializationError error = deserializeJson(json, file);
  file.close();
  if (error)
  {
    trc(F("Saved zone labels can't be read"));
    return;
  }
  zonecore::labelsFromJson(json, labels);
}

void saveNewZoneLabels(){
  if (!labelsToSave)
  {
    return;
  }
  labelsToSave = false;
  JsonDocument json;
  zonecore::labelsToJson(labels, json);
  File file = SPIFFS.open(kLabelsFile, "w");
  if (!file)
  {
    trc(F("Can't write the zone labels"));
    return;
  }
  serializeJson(json, file);
  file.close();
}

const char* zoneLabel(int zone){
  return zonecore::labelOf(labels, zone);
}

static uint32_t textHash(const char* text){
  uint32_t hash = 2166136261u;  // FNV-1a
  for (const char* at = text; *at != 0; at++)
  {
    hash ^= (uint8_t)*at;
    hash *= 16777619u;
  }
  return hash == 0 ? 1 : hash;
}

// Publish the zone's attributes, retained: its label, and its type once the zone definitions are known, as far
// as the zone settings select them. again: also when they are what was published last (for a broker that has
// just connected, or after the topic was emptied).
//
// Nothing is published while the label is selected but not known yet: it comes with the zone's next event. Until
// then the broker keeps what it has, which is the label from before the bridge's restart. Without the label in
// the selection there is nothing to wait for.
static void publishAttributes(int zone, int partition, bool again){
  const hass::ZoneAttributeSelection& select = zoneConfig().attributes;
  const char* label = zoneLabel(zone);
  if (select.label && label[0] == 0)
  {
    return;
  }
  int zoneType = zoneDefinitionsKnown() ? zoneDefinitions[zone - 1].type : -1;
  char output[192];
  if (hass::zoneAttributes(output, sizeof(output), label, zoneType,
                           zoneType >= 0 ? paradox::zoneTypeName(zoneType) : NULL, select) == 0)
  {
    return;
  }
  uint32_t hash = textHash(output);
  if (!again && publishedAttributes[zone - 1] == hash)
  {
    return;
  }
  char topic[96];
  hassZoneTopic(topic, sizeof(topic), partition, zone, "/attributes");
  // Remembered only when it went out, so the next event tries again otherwise
  if (mqttPublish(topic, output, true))
  {
    publishedAttributes[zone - 1] = hash;
  }
}

void handleZoneEvent(int zone, int partition, bool open, const String& eventLabel){
  String label = eventLabel;
  label.trim();
  // Also for a zone that isn't broadcast: the portal lists it by its label, and it is switched back on with
  // the state it has by then
  if (validZone(zone))
  {
    lastSeen[zone - 1] = open ? Seen::Open : Seen::Closed;
    if (zonecore::learnLabel(labels, zone, label.c_str()))
    {
      labelsToSave = true;  // written by saveNewZoneLabels(), not here
    }
  }
  if (!zoneBroadcastEnabled(zone))
  {
    return;
  }

  char topic[96];
  if (Hassio)
  {
    // Under the partition of the zone's definition: there publishDiscovery() announces the zone and
    // publishZoneTopics() keeps it. The event's partition needn't be that one (a zone that belongs to both
    // partitions has one topic); it counts only for a zone the definitions don't tell about.
    int topicPartition = zoneInUse(zone) ? zoneTopicPartition(zone) : partition;
    hassZoneTopic(topic, sizeof(topic), topicPartition, zone, "");
    sendMQTT(topic, open ? "ON" : "OFF", true);
    if (validZone(zone))
    {
      publishAttributes(zone, topicPartition, false);
    }
  }
  if (HomeKit)
  {
    char output[192];
    JsonDocument homekitmsg;
    homekitmsg["zone"] = zone;
    homekitmsg["zoneName"] = zoneLabelsPublished() ? label : String();  // the field stays, empty
    homekitmsg["partition"] = partition;
    homekitmsg["state"] = open;
    serializeJson(homekitmsg, output);
    snprintf(topic, sizeof(topic), "%s/zone%d", root_topicArmHomekit, zone);
    sendCharMQTT(topic, output, false);
  }
}

void publishZoneTopics(){
  if (!Hassio || !mqttConnected())
  {
    return;
  }
  char stateTopic[96];
  char attributesTopic[96];
  for (int zone = 1; zone <= paradox::kZoneCount; zone++)
  {
    // The partition of the zone's definition: the same topics as handleZoneEvent() publishes to and
    // publishDiscovery() announces
    int partition = zoneTopicPartition(zone);
    hassZoneTopic(stateTopic, sizeof(stateTopic), partition, zone, "");
    hassZoneTopic(attributesTopic, sizeof(attributesTopic), partition, zone, "/attributes");

    bool unused = zoneDefinitionsKnown() && !zoneInUse(zone);
    if (unused || !zoneBroadcastEnabled(zone))
    {
      // Every time, not only when something changed: a broker that was away when the zone was switched off
      // would otherwise keep its last state and its label for good
      mqttPublish(stateTopic, "", true);
      mqttPublish(attributesTopic, "", true);
      publishedAttributes[zone - 1] = 0;
      continue;
    }
    if (lastSeen[zone - 1] != Seen::NotYet)
    {
      mqttPublish(stateTopic, lastSeen[zone - 1] == Seen::Open ? "ON" : "OFF", true);
    }
    publishAttributes(zone, partition, true);
  }
}
