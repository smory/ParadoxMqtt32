// Home Assistant MQTT discovery: retained config messages on <prefix>/<component>/<node>/<object>/config
// that make Home Assistant create the entities by itself.
// https://www.home-assistant.io/integrations/mqtt/#mqtt-discovery
#ifndef HASS_DISCOVERY_H
#define HASS_DISCOVERY_H

#include <stddef.h>

namespace hass {

// The bridge that publishes the entities.
struct Bridge {
  const char* nodeId;             // unique per bridge: the node ID in config topics and the prefix of unique IDs
  const char* availabilityTopic;  // LWT topic: "ON" while the bridge is connected, "OFF" otherwise
};

// A device in Home Assistant's device registry.
struct Device {
  const char* id;            // identifier
  const char* name;
  const char* manufacturer;
  const char* model;
  const char* swVersion;     // shown as "Firmware"; NULL when unknown
  const char* viaDevice;     // id of the device this one is connected through; NULL for none
};

// Config topic, for example homeassistant/binary_sensor/paradox32CTL/zone3/config.
void configTopic(char* out, size_t outSize, const char* prefix, const char* component, const char* nodeId,
                 const char* objectId);

// The payload builders return the payload length, 0 if it didn't fit.

// Binary sensor for a zone ("ON" = open). deviceClass may be NULL. attributesTopic (may be NULL) carries JSON
// whose fields become the entity's attributes, for example {"label":"<zone label>"}.
size_t zoneConfig(char* out, size_t outSize, const Bridge& bridge, const Device& device, int zone,
                  const char* stateTopic, const char* attributesTopic, const char* deviceClass);

// Which of a zone's attributes to publish. A field left false is kept out of the JSON, so the user can switch
// single attributes off (see src/ZoneConfig). zoneType and typeName are left out anyway when they aren't known.
struct ZoneAttributeSelection {
  bool label;
  bool zoneType;          // "zone_type", the number
  bool zoneTypeFriendly;  // "zone_type_friendly", the name
};

// Attributes of a zone, for the attributesTopic of zoneConfig():
// {"label":"<zone label>","zone_type":9,"zone_type_friendly":"Instant (Sleep/Full Arm)"}. zoneType is negative
// while the zone definitions aren't known (zone_type and zone_type_friendly left out); typeName may be NULL (no
// zone_type_friendly). select keeps single attributes out; the result can be "{}" when all are off.
size_t zoneAttributes(char* out, size_t outSize, const char* label, int zoneType, const char* typeName,
                      const ZoneAttributeSelection& select);

// Alarm control panel for a partition. Home Assistant asks for the code on every arm and disarm and sends
// {"password":"<code>","Command":"<action>","Subcommand":"<partition>"} to commandTopic; the panel checks the
// code. The firmware's "pending" (exit delay) shows as "arming".
size_t alarmPanelConfig(char* out, size_t outSize, const Bridge& bridge, const Device& device, int partition,
                        const char* stateTopic, const char* commandTopic);

// Sensor "Last arm/disarm": state from the "text" field of the JSON on stateTopic ("Disarmed by <user>"),
// the other fields as attributes.
size_t armUserSensorConfig(char* out, size_t outSize, const Bridge& bridge, const Device& device,
                           const char* stateTopic);

// Diagnostic connectivity sensor "Connection" from the bridge's LWT (always available itself).
size_t connectionConfig(char* out, size_t outSize, const Bridge& bridge, const Device& device);

}  // namespace hass

#endif
