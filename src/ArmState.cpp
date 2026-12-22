#include "ArmState.h"

#include "Log.h"
#include "Mqtt.h"

paradoxArm hassioStatus[2];
paradoxArm homekitStatus[2];

void updateArmStatus(byte event, byte sub_event, byte partition){
  homekitStatus[partition].Partition = partition;
  hassioStatus[partition].Partition = partition;

  if (event == 2)
  {
    switch (sub_event)
    {
      case 4:
        hassioStatus[partition].stringArmStatus = "triggered";
        homekitStatus[partition].stringArmStatus = "ALARM_TRIGGERED";
        homekitStatus[partition].intArmStatus = (int)SecuritySystemCurrentStates::ALARM_TRIGGERED;
        break;

      case 11:
        if (TRACE)
          Debug.println("Disarmed set by updateArmStatus");
        hassioStatus[partition].stringArmStatus = "disarmed";
        homekitStatus[partition].stringArmStatus = "DISARMED";
        homekitStatus[partition].intArmStatus = SecuritySystemCurrentStates::DISARMED;
        break;

      case 12:
        hassioStatus[partition].stringArmStatus = "armed_away";
        homekitStatus[partition].stringArmStatus = "AWAY_ARM";
        homekitStatus[partition].intArmStatus = SecuritySystemCurrentStates::AWAY_ARM;
        break;

      case 14:
        hassioStatus[partition].stringArmStatus = "pending";
        break;

      default:
        break;
    }
  }
  else if (event == 6)
  {
    if (sub_event == 3)
    {
      hassioStatus[partition].stringArmStatus = "armed_home";
      homekitStatus[partition].stringArmStatus = "STAY_ARM";
      homekitStatus[partition].intArmStatus = SecuritySystemCurrentStates::STAY_ARM;
    }
    else if (sub_event == 4)
    {
      hassioStatus[partition].stringArmStatus = "armed_night";
      homekitStatus[partition].stringArmStatus = "NIGHT_ARM";
      homekitStatus[partition].intArmStatus = SecuritySystemCurrentStates::NIGHT_ARM;
    }
  }
}

void setArmStatusFromPanel(int partition, const paradox::PartitionStatus& flags){
  hassioStatus[partition].Partition = partition;
  homekitStatus[partition].Partition = partition;

  if (flags.alarm)
  {
    hassioStatus[partition].stringArmStatus = "triggered";
    homekitStatus[partition].stringArmStatus = "ALARM_TRIGGERED";
    homekitStatus[partition].intArmStatus = 4;
  }
  else if (flags.stay)
  {
    hassioStatus[partition].stringArmStatus = "armed_home";
    homekitStatus[partition].stringArmStatus = "STAY_ARM";
    homekitStatus[partition].intArmStatus = 0;
  }
  else if (flags.sleep)
  {
    hassioStatus[partition].stringArmStatus = "armed_night";
    homekitStatus[partition].stringArmStatus = "NIGHT_ARM";
    homekitStatus[partition].intArmStatus = 2;
  }
  else if (flags.arm)
  {
    hassioStatus[partition].stringArmStatus = "armed_away";
    homekitStatus[partition].stringArmStatus = "AWAY_ARM";
    homekitStatus[partition].intArmStatus = 1;
  }
  else
  {
    if (TRACE)
      Debug.println("Disarmed set by setArmStatusFromPanel");
    hassioStatus[partition].stringArmStatus = "disarmed";
    homekitStatus[partition].stringArmStatus = "DISARMED";
    homekitStatus[partition].intArmStatus = 3;
  }
}

void sendHomeBridgeState(int _partition, SecuritySystemStates _SystemState, SecuritySystemCurrentStates _SystemCurrentState)
{
  char output[256];
  char topic[100];
  JsonDocument root;
  String characteristic = _SystemState == SecuritySystemStates::SecuritySystemCurrentState ? "SecuritySystemCurrentState" : "SecuritySystemTargetState";
  root[characteristic] = _SystemCurrentState;

  serializeJson(root, output);
  sprintf(topic, "%s/%d/armState", root_topicArmHomekit, _partition);
  sendCharMQTT(topic, output, false);
}

// True once an event or a status read has shown the partition's arm state. Until then the state is empty, and
// publishing that would remove the state the broker retains from before the bridge's restart (and tell HomeKit
// "armed stay", which is what 0 means there).
static bool known(const paradoxArm& status){
  return status.stringArmStatus.length() > 0;
}

void sendArmStatus(){
  char ZoneTopic[128];
  int partitions = usePartitions ? 2 : 1;
  for (int partition = 0; partition < partitions; partition++)
  {
    if (Hassio && known(hassioStatus[partition]))
    {
      sprintf(ZoneTopic, "%s/%d", root_topicHassioArm, hassioStatus[partition].Partition);
      sendMQTT(ZoneTopic, hassioStatus[partition].stringArmStatus, true);
    }
  }
  for (int partition = 0; partition < partitions; partition++)
  {
    if (HomeKit && known(homekitStatus[partition]))
    {
      sendHomeBridgeState(homekitStatus[partition].Partition, SecuritySystemStates::SecuritySystemCurrentState,
                          static_cast<SecuritySystemCurrentStates>(homekitStatus[partition].intArmStatus));
    }
  }
}
