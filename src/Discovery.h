// Home Assistant MQTT discovery: announces the alarm panel (partition 0, and 1 with usePartitions), the
// "Last arm/disarm" sensor and the zones the panel uses, so Home Assistant creates the entities.
// Zone names are generic ("Zone 3"): no panel labels.
#ifndef DISCOVERY_H
#define DISCOVERY_H

#include "main.h"

// Subscribe to Home Assistant's status topic and announce everything (call when MQTT connects).
void startDiscovery();

// Publish the retained config messages. With clearDisabledZones, zones that aren't in use get an empty config,
// which removes them from Home Assistant (after the zone definitions changed).
void publishDiscovery(bool clearDisabledZones);

// Handle a message on Home Assistant's status topic: announce again when Home Assistant comes online.
// Returns false for other topics.
bool handleDiscoveryMessage(const char* topic, const byte* payload, unsigned int length);

#endif
