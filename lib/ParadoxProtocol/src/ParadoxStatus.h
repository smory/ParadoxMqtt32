// Panel status blocks: replies to a memory read of kRamStatusBase + 0 and + 1.
// Byte positions are of the whole 37-byte reply frame (the data starts at byte 4).
#ifndef PARADOX_STATUS_H
#define PARADOX_STATUS_H

#include <stdint.h>

namespace paradox {

const int kZoneCount = 32;

// Status block 0: troubles, power and open zones.
struct SystemStatus {
  bool timerLoss;       // byte 4 bit 7
  bool powerTrouble;    // byte 4 bit 1
  bool acFailure;       // byte 6 bit 1
  bool batteryTrouble;  // byte 6 bit 0
  bool telephoneLine;   // byte 8 bit 0
  uint8_t acInputLevel;     // byte 15, raw
  uint8_t powerSupplyLevel; // byte 16, raw
  uint8_t batteryLevel;     // byte 17, raw
  bool zoneOpen[kZoneCount];  // bytes 19-22, zone 1 = bit 0 of byte 19
};

void parseStatusBlock0(const uint8_t* frame, SystemStatus& out);

// Status block 1: arm and alarm flags of one partition.
struct PartitionStatus {
  bool fire;
  bool audible;
  bool silent;
  bool alarm;
  bool stay;
  bool sleep;
  bool arm;
  bool zoneBypassed;
};

// Partition 0 flags are in bytes 17-18, partition 1 in bytes 21-22.
void parseStatusBlock1(const uint8_t* frame, PartitionStatus out[2]);

}  // namespace paradox

#endif
