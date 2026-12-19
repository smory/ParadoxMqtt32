// Home Assistant MQTT discovery: retained config messages on <prefix>/<component>/<node>/<object>/config
// that make Home Assistant create the entities by itself.
// https://www.home-assistant.io/integrations/mqtt/#mqtt-discovery
#ifndef HASS_DISCOVERY_H
#define HASS_DISCOVERY_H

#include <stddef.h>

namespace hass {

// The device the entities belong to.
struct Device {
  const char* nodeId;             // unique per bridge, also the prefix of unique IDs (the hostname)
  const char* name;               // device name shown in Home Assistant
  const char* model;
  const char* swVersion;
  const char* availabilityTopic;  // LWT topic: "ON" while the bridge is connected, "OFF" otherwise
};

// Config topic, for example homeassistant/binary_sensor/paradox32CTL/zone3/config.
void configTopic(char* out, size_t outSize, const char* prefix, const char* component, const char* nodeId,
                 const char* objectId);

// Binary sensor for a zone ("ON" = open). deviceClass may be NULL. Returns the payload length, 0 if it didn't fit.
size_t zoneConfig(char* out, size_t outSize, const Device& device, int zone, const char* stateTopic,
                  const char* deviceClass);

// Alarm control panel for a partition. Home Assistant asks for the code on every arm and disarm and sends
// {"password":"<code>","Command":"<action>","Subcommand":"<partition>"} to commandTopic; the panel checks the
// code. The firmware's "pending" (exit delay) shows as "arming". Returns the payload length, 0 if it didn't fit.
size_t alarmPanelConfig(char* out, size_t outSize, const Device& device, int partition, const char* stateTopic,
                        const char* commandTopic);

// Sensor "Last arm/disarm": state from the "text" field of the JSON on stateTopic ("Disarmed by <user>"),
// the other fields as attributes. Returns the payload length, 0 if it didn't fit.
size_t armUserSensorConfig(char* out, size_t outSize, const Device& device, const char* stateTopic);

}  // namespace hass

#endif
