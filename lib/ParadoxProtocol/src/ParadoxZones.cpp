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

}  // namespace paradox
