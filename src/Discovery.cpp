#include "Discovery.h"

#include <HassDiscovery.h>

#include "Log.h"
#include "Mqtt.h"
#include "PanelInfo.h"
#include "Zones.h"
#include "ZoneConfig.h"

static char statusTopic[64];  // <prefix>/status: "online" when Home Assistant starts
static char bridgeId[32];     // <Hostname>_bridge

static hass::Bridge bridge(){
  hass::Bridge b = {Hostname, LWT};
  return b;
}

// The ESP32 running this firmware.
static hass::Device bridgeDevice(){
  snprintf(bridgeId, sizeof(bridgeId), "%s_bridge", Hostname);
  hass::Device d = {bridgeId, "Paradox bridge", "ParadoxMqtt32", "ESP32", firmware, NULL};
  return d;
}

// The alarm panel, connected through the bridge. Model and firmware once a login has shown them.
static hass::Device panelDevice(char* model, size_t modelSize, char* swVersion, size_t swVersionSize){
  const char* sw = NULL;
  snprintf(model, modelSize, "Paradox panel");
  if (panelInfoKnown())
  {
    const char* name = paradox::panelModelName(panelInfo().productId);
    if (name != NULL)
    {
      snprintf(model, modelSize, "%s", name);
    }
    else
    {
      snprintf(model, modelSize, "Paradox panel (product %u)", panelInfo().productId);
    }
    paradox::formatPanelFirmware(panelInfo(), swVersion, swVersionSize);
    sw = swVersion;
  }
  snprintf(bridgeId, sizeof(bridgeId), "%s_bridge", Hostname);
  // Same identifier as before the bridge became a device of its own, so the existing device is kept.
  hass::Device d = {Hostname, "Paradox alarm", "Paradox", model, sw, bridgeId};
  return d;
}

static void publishConfig(const char* component, const char* objectId, const char* payload){
  char topic[128];
  hass::configTopic(topic, sizeof(topic), HassDiscoveryPrefix, component, Hostname, objectId);
  if (!mqttPublish(topic, payload, true))
  {
    trc("Discovery publish failed: " + String(topic));
  }
}

void publishDiscovery(){
  if (!UseHassDiscovery || !Hassio || !mqttConnected())
  {
    return;
  }
  trc(F("Publishing Home Assistant discovery"));
  hass::Bridge b = bridge();
  static char payload[MqttBufferSize];
  char stateTopic[64];

  // The bridge device first, so the panel's "connected via" finds it
  hass::Device bridgeDev = bridgeDevice();
  if (hass::connectionConfig(payload, sizeof(payload), b, bridgeDev) > 0)
  {
    publishConfig("binary_sensor", "connection", payload);
  }

  char model[40];
  char swVersion[24];
  hass::Device d = panelDevice(model, sizeof(model), swVersion, sizeof(swVersion));

  int partitions = usePartitions ? 2 : 1;
  for (int partition = 0; partition < partitions; partition++)
  {
    snprintf(stateTopic, sizeof(stateTopic), "%s/%d", root_topicHassioArm, partition);
    if (hass::alarmPanelConfig(payload, sizeof(payload), b, d, partition, stateTopic, root_topicIn) > 0)
    {
      char objectId[16];
      snprintf(objectId, sizeof(objectId), "partition%d", partition);
      publishConfig("alarm_control_panel", objectId, payload);
    }
  }

  snprintf(stateTopic, sizeof(stateTopic), "%s", root_topicArmUser);
  if (hass::armUserSensorConfig(payload, sizeof(payload), b, d, stateTopic) > 0)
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
    // Same topics as the zone events publish to (PanelEvents). With usePartitions they have the event's
    // partition (0 or 1); the zone definition stores the partition 1-based (1 or 2).
    int partition = def.partition > 0 ? def.partition - 1 : 0;
    char attributesTopic[80];
    hassZoneTopic(attributesTopic, sizeof(attributesTopic), partition, zone, "/attributes");
    // A zone the panel doesn't use, or one the user switched off in the portal: removed from Home Assistant.
    if (def.type == paradox::kZoneDisabled || !zoneBroadcastEnabled(zone))
    {
      // Every time, not only when the definitions change: a clear skipped while MQTT was down would
      // otherwise never be sent, because the cache already matches the panel.
      publishConfig("binary_sensor", objectId, "");
      mqttPublish(attributesTopic, "", true);  // drop a retained label too
      continue;
    }
    hassZoneTopic(stateTopic, sizeof(stateTopic), partition, zone, "");
    if (hass::zoneConfig(payload, sizeof(payload), b, d, zone, stateTopic, attributesTopic,
                         zoneDeviceClass(zone)) > 0)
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
  mqttSubscribe(statusTopic);
  publishDiscovery();
}

bool handleDiscoveryMessage(const char* topic, const byte* payload, unsigned int length){
  if (statusTopic[0] == 0 || strcmp(topic, statusTopic) != 0)
  {
    return false;
  }
  if (length == 6 && memcmp(payload, "online", 6) == 0)
  {
    publishDiscovery();
  }
  return true;
}
