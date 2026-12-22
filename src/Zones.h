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

// The partition in the zone's topics (see hassZoneTopic()): 0 or 1, from the zone's definition (see
// paradox::zonePartitionIndex(): a zone of both partitions is under 0). 0 while the definitions aren't known.
// Discovery announces a zone's topics with it, and ZoneState publishes to them: a zone in use is under this
// partition whatever partition its events name, so both always mean the same topics.
int zoneTopicPartition(int zone);

// Load the cached definitions (call after mounting SPIFFS).
void loadZoneDefinitions();

// Call while the panel session is open: reads the definitions once per boot, or again when force is true.
// Publishes the result on the status topic, and when they changed, the discovery messages and the zone topics.
void readZoneDefinitionsIfNeeded(bool force);

#endif
