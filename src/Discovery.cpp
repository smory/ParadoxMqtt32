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
    char objectId[16];
    snprintf(objectId, sizeof(objectId), "zone%d", zone);
    // A zone the panel doesn't use, or one that is switched off on the portal's Zones page: an empty config
    // removes it from Home Assistant. (What the broker retains of the zone itself is removed by
    // publishZoneTopics().)
    if (!zoneInUse(zone) || !zoneBroadcastEnabled(zone))
    {
      // Every time, not only when something changed: a removal skipped while MQTT was down would otherwise
      // never be sent, because the cache and the settings already say so.
      publishConfig("binary_sensor", objectId, "");
      continue;
    }
    // The topics the zone's events are published to (ZoneState)
    int partition = zoneTopicPartition(zone);
    char attributesTopic[80];
    hassZoneTopic(attributesTopic, sizeof(attributesTopic), partition, zone, "/attributes");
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
