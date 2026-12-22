// Home Assistant MQTT discovery, two devices:
// - "Paradox alarm" (panel model and firmware): the alarm panel (partition 0, and 1 with usePartitions), the
//   "Last arm/disarm" sensor and the zones the panel uses, except those switched off on the portal's Zones page
//   (ZoneConfig.h). Zone names are generic ("Zone 3"): no panel labels.
// - "Paradox bridge" (this ESP32, firmware version from git) with a diagnostic "Connection" sensor.
#ifndef DISCOVERY_H
#define DISCOVERY_H

#include "main.h"

// Subscribe to Home Assistant's status topic and announce everything (call when MQTT connects).
void startDiscovery();

// Publish the retained config messages. Zones that aren't in use or are switched off get an empty config, which
// removes them from Home Assistant (and is ignored for zones it doesn't know). A zone that is switched on again
// is announced again, with the same unique ID as before.
void publishDiscovery();

// Handle a message on Home Assistant's status topic: announce again when Home Assistant comes online.
// Returns false for other topics.
bool handleDiscoveryMessage(const char* topic, const byte* payload, unsigned int length);

#endif
