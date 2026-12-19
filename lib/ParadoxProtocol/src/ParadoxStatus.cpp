#include "ParadoxStatus.h"

namespace paradox {

static bool bit(uint8_t value, int n) {
  return (value >> n) & 1;
}

void parseStatusBlock0(const uint8_t* frame, SystemStatus& out) {
  out.timerLoss = bit(frame[4], 7);
  out.powerTrouble = bit(frame[4], 1);
  out.acFailure = bit(frame[6], 1);
  out.batteryTrouble = bit(frame[6], 0);
  out.telephoneLine = bit(frame[8], 0);
  out.acInputLevel = frame[15];
  out.powerSupplyLevel = frame[16];
  out.batteryLevel = frame[17];
  for (int zone = 0; zone < kZoneCount; zone++) {
    out.zoneOpen[zone] = bit(frame[19 + zone / 8], zone % 8);
  }
}

void parseStatusBlock1(const uint8_t* frame, PartitionStatus out[2]) {
  for (int partition = 0; partition < 2; partition++) {
    uint8_t flags = frame[17 + partition * 4];
    PartitionStatus& p = out[partition];
    p.fire = bit(flags, 7);
    p.audible = bit(flags, 6);
    p.silent = bit(flags, 5);
    p.alarm = bit(flags, 4);
    p.stay = bit(flags, 2);
    p.sleep = bit(flags, 1);
    p.arm = bit(flags, 0);
    p.zoneBypassed = bit(frame[18 + partition * 4], 3);
  }
}

}  // namespace paradox
