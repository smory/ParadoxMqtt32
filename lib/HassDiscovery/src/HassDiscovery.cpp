#include "HassDiscovery.h"

#include <ArduinoJson.h>
#include <stdio.h>

namespace hass {

void configTopic(char* out, size_t outSize, const char* prefix, const char* component, const char* nodeId,
                 const char* objectId) {
  snprintf(out, outSize, "%s/%s/%s/%s/config", prefix, component, nodeId, objectId);
}

static void addDevice(JsonDocument& doc, const Device& device) {
  JsonObject dev = doc["device"].to<JsonObject>();
  JsonArray ids = dev["identifiers"].to<JsonArray>();
  ids.add(device.id);
  dev["name"] = device.name;
  dev["manufacturer"] = device.manufacturer;
  dev["model"] = device.model;
  if (device.swVersion != NULL) {
    dev["sw_version"] = device.swVersion;
  }
  if (device.viaDevice != NULL) {
    dev["via_device"] = device.viaDevice;
  }
}

// Fields every entity has: unique ID, availability (unless it is the availability itself) and the device.
static void addCommon(JsonDocument& doc, const Bridge& bridge, const Device& device, const char* objectId,
                      char* uniqueId, size_t uniqueIdSize, bool withAvailability) {
  snprintf(uniqueId, uniqueIdSize, "%s_%s", bridge.nodeId, objectId);
  doc["unique_id"] = (const char*)uniqueId;
  if (withAvailability) {
    doc["availability_topic"] = bridge.availabilityTopic;
    doc["payload_available"] = "ON";
    doc["payload_not_available"] = "OFF";
  }
  addDevice(doc, device);
}

static size_t finish(JsonDocument& doc, char* out, size_t outSize) {
  if (doc.overflowed() || measureJson(doc) >= outSize) {
    if (outSize > 0) {
      out[0] = 0;
    }
    return 0;
  }
  return serializeJson(doc, out, outSize);
}

size_t zoneConfig(char* out, size_t outSize, const Bridge& bridge, const Device& device, int zone,
                  const char* stateTopic, const char* attributesTopic, const char* deviceClass) {
  JsonDocument doc;
  char objectId[16];
  snprintf(objectId, sizeof(objectId), "zone%d", zone);
  char name[16];
  snprintf(name, sizeof(name), "Zone %d", zone);
  char uniqueId[64];

  doc["name"] = (const char*)name;
  doc["state_topic"] = stateTopic;
  doc["payload_on"] = "ON";
  doc["payload_off"] = "OFF";
  if (attributesTopic != NULL) {
    doc["json_attributes_topic"] = attributesTopic;
  }
  if (deviceClass != NULL) {
    doc["device_class"] = deviceClass;
  }
  addCommon(doc, bridge, device, objectId, uniqueId, sizeof(uniqueId), true);
  return finish(doc, out, outSize);
}

size_t zoneAttributes(char* out, size_t outSize, const char* label, int zoneType, const char* typeName,
                      const ZoneAttributeSelection& select) {
  JsonDocument doc;
  doc.to<JsonObject>();  // stays "{}" rather than "null" when every attribute is switched off
  if (select.label) {
    doc["label"] = label;
  }
  if (zoneType >= 0) {
    if (select.zoneType) {
      doc["zone_type"] = zoneType;
    }
    if (select.zoneTypeFriendly && typeName != NULL) {
      doc["zone_type_friendly"] = typeName;
    }
  }
  return finish(doc, out, outSize);
}

size_t alarmPanelConfig(char* out, size_t outSize, const Bridge& bridge, const Device& device, int partition,
                        const char* stateTopic, const char* commandTopic) {
  JsonDocument doc;
  char objectId[16];
  snprintf(objectId, sizeof(objectId), "partition%d", partition);
  char name[24];
  if (partition == 0) {
    snprintf(name, sizeof(name), "Alarm");
  } else {
    snprintf(name, sizeof(name), "Alarm partition %d", partition);
  }
  char commandTemplate[96];
  snprintf(commandTemplate, sizeof(commandTemplate),
           "{\"password\":\"{{ code }}\",\"Command\":\"{{ action }}\",\"Subcommand\":\"%d\"}", partition);
  char uniqueId[64];

  doc["name"] = (const char*)name;
  doc["state_topic"] = stateTopic;
  doc["value_template"] = "{{ 'arming' if value == 'pending' else value }}";
  doc["command_topic"] = commandTopic;
  doc["command_template"] = (const char*)commandTemplate;
  doc["code"] = "REMOTE_CODE";
  doc["code_arm_required"] = true;
  doc["code_disarm_required"] = true;
  doc["payload_disarm"] = "disarm";
  doc["payload_arm_home"] = "stay";
  doc["payload_arm_away"] = "arm";
  doc["payload_arm_night"] = "sleep";
  JsonArray features = doc["supported_features"].to<JsonArray>();
  features.add("arm_home");
  features.add("arm_away");
  features.add("arm_night");
  addCommon(doc, bridge, device, objectId, uniqueId, sizeof(uniqueId), true);
  return finish(doc, out, outSize);
}

size_t armUserSensorConfig(char* out, size_t outSize, const Bridge& bridge, const Device& device,
                           const char* stateTopic) {
  JsonDocument doc;
  char uniqueId[64];
  doc["name"] = "Last arm/disarm";
  doc["state_topic"] = stateTopic;
  doc["value_template"] = "{{ value_json.text }}";
  doc["json_attributes_topic"] = stateTopic;
  doc["icon"] = "mdi:account-lock";
  addCommon(doc, bridge, device, "last_arm_user", uniqueId, sizeof(uniqueId), true);
  return finish(doc, out, outSize);
}

size_t connectionConfig(char* out, size_t outSize, const Bridge& bridge, const Device& device) {
  JsonDocument doc;
  char uniqueId[64];
  doc["name"] = "Connection";
  doc["state_topic"] = bridge.availabilityTopic;
  doc["payload_on"] = "ON";
  doc["payload_off"] = "OFF";
  doc["device_class"] = "connectivity";
  doc["entity_category"] = "diagnostic";
  addCommon(doc, bridge, device, "connection", uniqueId, sizeof(uniqueId), false);
  return finish(doc, out, outSize);
}

}  // namespace hass
