// Arm state of the two partitions, as Home Assistant (hassio/Arm/N) and HomeKit (HomeKit/N/armState) see it.
#ifndef ARM_STATE_H
#define ARM_STATE_H

#include "main.h"

struct paradoxArm {
  int intArmStatus;        // SecuritySystemCurrentStates (HomeKit)
  String stringArmStatus;  // "disarmed", "armed_home", "armed_night", "armed_away", "pending", "triggered" (HA) or HomeKit names
  int Partition;
  int sent;                // intArmStatus last published from an event
  int TargetState;
};

extern paradoxArm hassioStatus[2];
extern paradoxArm homekitStatus[2];

// Update the arm state from a partition status event (2/x) or an arming-mode event (6/3, 6/4).
void updateArmStatus(byte event, byte sub_event, byte partition);

// Update the arm state from the flags in status block 1.
void setArmStatusFromPanel(int partition, const paradox::PartitionStatus& flags);

// Publish the arm state of partition 0 (and 1 with usePartitions) to the HA and HomeKit topics.
void sendArmStatus();

void sendHomeBridgeState(int _partition, SecuritySystemStates _SystemState, SecuritySystemCurrentStates _SystemCurrentState);

#endif
