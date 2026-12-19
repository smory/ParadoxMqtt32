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

// Load the cached definitions (call after mounting SPIFFS).
void loadZoneDefinitions();

// Call while the panel session is open: reads the definitions once per boot, or again when force is true.
// Publishes the result on the status topic.
void readZoneDefinitionsIfNeeded(bool force);

#endif
