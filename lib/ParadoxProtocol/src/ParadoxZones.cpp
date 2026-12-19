#include "ParadoxZones.h"

#include <string.h>

namespace paradox {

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
