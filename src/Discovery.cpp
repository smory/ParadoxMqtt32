#include "Discovery.h"

#include <HassDiscovery.h>

#include "Log.h"
#include "Mqtt.h"
#include "Zones.h"

static char statusTopic[64];  // <prefix>/status: "online" when Home Assistant starts

static hass::Device device(){
  hass::Device d = {Hostname, "Paradox alarm", "Paradox panel (ParadoxMqtt32)", firmware, LWT};
  return d;
}

static void publishConfig(const char* component, const char* objectId, const char* payload){
  char topic[128];
  hass::configTopic(topic, sizeof(topic), HassDiscoveryPrefix, component, Hostname, objectId);
  if (!client.publish(topic, payload, true))
  {
    trc("Discovery publish failed: " + String(topic));
  }
}

void publishDiscovery(bool clearDisabledZones){
  if (!UseHassDiscovery || !Hassio || !client.connected())
  {
    return;
  }
  trc(F("Publishing Home Assistant discovery"));
  hass::Device d = device();
  static char payload[MqttBufferSize];
  char stateTopic[64];

  int partitions = usePartitions ? 2 : 1;
  for (int partition = 0; partition < partitions; partition++)
  {
    snprintf(stateTopic, sizeof(stateTopic), "%s/%d", root_topicHassioArm, partition);
    if (hass::alarmPanelConfig(payload, sizeof(payload), d, partition, stateTopic, root_topicIn) > 0)
    {
      char objectId[16];
      snprintf(objectId, sizeof(objectId), "partition%d", partition);
      publishConfig("alarm_control_panel", objectId, payload);
    }
  }

  snprintf(stateTopic, sizeof(stateTopic), "%s", root_topicArmUser);
  if (hass::armUserSensorConfig(payload, sizeof(payload), d, stateTopic) > 0)
  {
    publishConfig("sensor", "last_arm_user", payload);
  }

  if (!zoneDefinitionsKnown())
  {
    trc(F("Zone definitions not known yet: no zones announced"));
    return;
  }
  for (int zone = 1; zone <= paradox::kZoneCount; zone++)
  {
    const paradox::ZoneDefinition& def = zoneDefinitions[zone - 1];
    char objectId[16];
    snprintf(objectId, sizeof(objectId), "zone%d", zone);
    if (def.type == paradox::kZoneDisabled)
    {
      if (clearDisabledZones)
      {
        publishConfig("binary_sensor", objectId, "");
      }
      continue;
    }
    // Same topic as the zone events publish to (PanelEvents). With usePartitions that has the event's
    // partition (0 or 1); the zone definition stores the partition 1-based (1 or 2).
    if (usePartitions)
    {
      int partition = def.partition > 0 ? def.partition - 1 : 0;
      snprintf(stateTopic, sizeof(stateTopic), "%s/%d/zone%d", root_topicHassio, partition, zone);
    }
    else
    {
      snprintf(stateTopic, sizeof(stateTopic), "%s/zone%d", root_topicHassio, zone);
    }
    if (hass::zoneConfig(payload, sizeof(payload), d, zone, stateTopic, paradox::zoneDeviceClass(def.type)) > 0)
    {
      publishConfig("binary_sensor", objectId, payload);
    }
  }
}

void startDiscovery(){
  if (!UseHassDiscovery || !Hassio)
  {
    return;
  }
  snprintf(statusTopic, sizeof(statusTopic), "%s/status", HassDiscoveryPrefix);
  client.subscribe(statusTopic);
  publishDiscovery(false);
}

bool handleDiscoveryMessage(const char* topic, const byte* payload, unsigned int length){
  if (statusTopic[0] == 0 || strcmp(topic, statusTopic) != 0)
  {
    return false;
  }
  if (length == 6 && memcmp(payload, "online", 6) == 0)
  {
    publishDiscovery(false);
  }
  return true;
}
