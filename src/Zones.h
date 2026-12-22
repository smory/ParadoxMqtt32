// Which zones the panel uses, from its zone definitions (type and partition per zone, no labels).
// They are read from the panel after a login (the panel allows memory reads only in a session) and cached
// in /zones.json, so they are known at boot without a login.
#ifndef ZONES_H
#define ZONES_H

#include <ParadoxZones.h>

#include "main.h"

extern paradox::ZoneDefinition zoneDefinitions[paradox::kZoneCount];

// True once the definitions came from the cache or the panel.
bool zoneDefinitionsKnown();

// True when the panel uses the zone (1..kZoneCount). False while the definitions aren't known.
bool zoneInUse(int zone);

// The partition in the zone's topics (see hassZoneTopic()): 0 or 1, as the zone's events have it. The definitions
// store it 1-based. 0 while they aren't known.
int zoneTopicPartition(int zone);

// Load the cached definitions (call after mounting SPIFFS).
void loadZoneDefinitions();

// Call while the panel session is open: reads the definitions once per boot, or again when force is true.
// Publishes the result on the status topic, and when they changed, the discovery messages and the zone topics.
void readZoneDefinitionsIfNeeded(bool force);

#endif
