#include "ParadoxZones.h"

#include <string.h>

namespace paradox {

// Zone definitions 0-26 as the MG5050 installation guide names them. PAI has 23 and 24 the other way round; the
// guide gives these numbers in its list, its zone descriptions and its zone definition status table.
static const char* const kZoneTypeNames[] = {
    "Disabled",
    "Entry Delay 1",
    "Entry Delay 2",
    "Entry Delay 1 (Full Arm)",
    "Entry Delay 2 (Full Arm)",
    "Follow",
    "Follow (Sleep/Full Arm)",
    "Follow (Full Arm)",
    "Instant",
    "Instant (Sleep/Full Arm)",
    "Instant (Full Arm)",
    "Instant Fire",
    "Delayed Fire",
    "Instant Fire Silent",
    "Delayed Fire Silent",
    "24Hr. Buzzer",
    "24Hr. Burglary",
    "24Hr. Hold-up",
    "24Hr. Gas",
    "24Hr. Heat",
    "24Hr. Water",
    "24Hr. Freeze",
    "24Hr. Panic",
    "Instant No Pre-Alarm",
    "Follow No Pre-Alarm",
    "Keyswitch Maintain",
    "Keyswitch Momentary",
};

const char* zoneTypeName(uint8_t type) {
  if (type >= sizeof(kZoneTypeNames) / sizeof(kZoneTypeNames[0])) {
    return NULL;
  }
  return kZoneTypeNames[type];
}

uint16_t zoneDefinitionReadAddress(int index) {
  return kZoneDefinitionsAddress + index * kMemoryReadSize;
}

void parseZoneDefinitions(const uint8_t* data, ZoneDefinition out[kZoneCount]) {
  for (int zone = 0; zone < kZoneCount; zone++) {
    const uint8_t* d = data + zone * kZoneDefinitionSize;
    out[zone].type = d[0];
    out[zone].partition = d[1];
    out[zone].options = d[2];
  }
}

int zonePartitionIndex(uint8_t assignment) {
  return assignment == kZonePartition2 ? 1 : 0;
}

const char* zoneDeviceClass(uint8_t type) {
  switch (type) {
    case kZoneInstantFire:
    case kZoneDelayedFire:
    case kZoneInstantFireSilent:
    case kZoneDelayedFireSilent:
      return "smoke";
    case kZoneGas24h:
      return "gas";
    case kZoneHeat24h:
      return "heat";
    case kZoneWater24h:
      return "moisture";
    case kZoneFreeze24h:
      return "cold";
    case kZoneHoldUp24h:
    case kZonePanic24h:
      return "safety";
    default:
      return NULL;
  }
}

bool eventHasZoneLabel(uint8_t event) {
  switch (event) {
    case 0:   // zone OK
    case 1:   // zone open
    case 12:  // cold start wireless zone
    case 14:  // bypass programming
    case 16:  // wireless smoke maintenance signal
    case 17:  // delay zone alarm transmission
    case 18:  // zone signal strength weak 1
    case 19:  // ... weak 2
    case 20:  // ... weak 3
    case 21:  // ... weak 4
    case 24:  // fire delay started
    case 28:  // StayD pass acknowledged
    case 35:  // zone bypassed
    case 36:  // zone in alarm
    case 37:  // fire alarm
    case 38:  // zone alarm restore
    case 39:  // fire alarm restore
    case 41:  // zone shutdown
    case 42:  // zone tampered
    case 43:  // zone tamper restore
    case 49:  // low battery on zone
    case 50:  // low battery on zone restore
    case 51:  // zone supervision trouble
    case 52:  // zone supervision restore
    case 58:  // zone forced
    case 59:  // zone included
      return true;
    default:
      return false;
  }
}

}  // namespace paradox
