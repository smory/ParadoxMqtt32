// Zone definitions from the panel's EEPROM (Magellan/Spectra layout from Paradox Alarm Interface):
// 3 bytes per zone (type, partition, options) from address 0x0730, read 32 bytes at a time.
// No labels: those are elsewhere in the EEPROM and aren't read.
#ifndef PARADOX_ZONES_H
#define PARADOX_ZONES_H

#include <stddef.h>
#include <stdint.h>

#include "ParadoxStatus.h"

namespace paradox {

const uint16_t kZoneDefinitionsAddress = 0x0730;
const int kZoneDefinitionSize = 3;
const int kMemoryReadSize = 32;  // data bytes in a memory read reply (frame bytes 4-35)
const int kZoneDefinitionsBytes = kZoneCount * kZoneDefinitionSize;  // 96: three reads
const int kZoneDefinitionReads = (kZoneDefinitionsBytes + kMemoryReadSize - 1) / kMemoryReadSize;

// Zone types (first byte of a zone definition)
const uint8_t kZoneDisabled = 0;
const uint8_t kZoneInstantFire = 11;
const uint8_t kZoneDelayedFire = 12;
const uint8_t kZoneInstantFireSilent = 13;
const uint8_t kZoneDelayedFireSilent = 14;
const uint8_t kZoneHoldUp24h = 17;
const uint8_t kZoneGas24h = 18;
const uint8_t kZoneHeat24h = 19;
const uint8_t kZoneWater24h = 20;
const uint8_t kZoneFreeze24h = 21;
const uint8_t kZonePanic24h = 22;

// Partition assignment (second byte of a zone definition), as the panel's programming has it
const uint8_t kZonePartition1 = 1;
const uint8_t kZonePartition2 = 2;
const uint8_t kZoneBothPartitions = 3;

struct ZoneDefinition {
  uint8_t type;       // kZone... value; 0 = disabled
  uint8_t partition;  // kZonePartition... value: 1-based (1 = partition 0 in events and topics), 3 = both
  uint8_t options;    // bit flags (auto shutdown, bypassable, RF supervision, alarm type ...)
};

// The one partition a zone is listed under, as events and topics count them (0 or 1), from the partition
// assignment of its definition: 1 for partition 2, else 0. A zone that belongs to both partitions is listed
// under 0, as is one whose assignment is none of the three.
int zonePartitionIndex(uint8_t assignment);

// Address of memory read number index (0 .. kZoneDefinitionReads-1).
uint16_t zoneDefinitionReadAddress(int index);

// Parse the kZoneDefinitionsBytes bytes of zone definitions (the data of the reads, in order).
void parseZoneDefinitions(const uint8_t* data, ZoneDefinition out[kZoneCount]);

// The zone type's name as Paradox's MG5050 installation guide gives it, for example "Instant (Sleep/Full Arm)":
// how the zone alarms and in which arm modes it is armed (without a mode: in all of them). NULL for a type the
// guide doesn't list.
const char* zoneTypeName(uint8_t type);

// Home Assistant binary_sensor device class for a zone type, or NULL when the type doesn't tell
// (delay, instant and follow zones can be doors, windows or motion sensors).
const char* zoneDeviceClass(uint8_t type);

// True for a panel event that is about one zone, whose label is then that zone's label: the zone opening and
// closing, its bypass, alarm, tamper, shutdown, weak signal, low battery, supervision and so on. These are the
// events of type "zone" in Paradox Alarm Interface's event map for these panels, and event 12 (cold start of a
// wireless zone), which has a zone's label too. The labels of other events are a user's, a module's or none.
bool eventHasZoneLabel(uint8_t event);

}  // namespace paradox

#endif
