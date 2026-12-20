// Tests for lib/HassDiscovery. They run on the computer: pio test -e native
#include <ArduinoJson.h>
#include <HassDiscovery.h>
#include <string.h>
#include <unity.h>

void setUp() {}
void tearDown() {}

static const hass::Bridge kBridge = {"bridge1", "bridge1/LWT"};
static const hass::Device kPanel = {"bridge1", "Paradox alarm", "Paradox", "MG5050", "4.92 (build 4)", "bridge1_bridge"};
static const hass::Device kBridgeDevice = {"bridge1_bridge", "Paradox bridge", "ParadoxMqtt32", "ESP32", "abc1234", NULL};

static void test_config_topic() {
  char topic[96];
  hass::configTopic(topic, sizeof(topic), "homeassistant", "binary_sensor", "bridge1", "zone3");
  TEST_ASSERT_EQUAL_STRING("homeassistant/binary_sensor/bridge1/zone3/config", topic);
}

static void test_zone_config() {
  char payload[1024];
  TEST_ASSERT_TRUE(hass::zoneConfig(payload, sizeof(payload), kBridge, kPanel, 3, "bridge1/hassio/zone3",
                                    "bridge1/hassio/zone3/attributes", NULL) > 0);
  StaticJsonDocument<1536> doc;
  TEST_ASSERT_FALSE(deserializeJson(doc, payload));
  TEST_ASSERT_EQUAL_STRING("Zone 3", doc["name"]);
  TEST_ASSERT_EQUAL_STRING("bridge1_zone3", doc["unique_id"]);
  TEST_ASSERT_EQUAL_STRING("bridge1/hassio/zone3", doc["state_topic"]);
  TEST_ASSERT_EQUAL_STRING("ON", doc["payload_on"]);
  TEST_ASSERT_EQUAL_STRING("OFF", doc["payload_off"]);
  TEST_ASSERT_EQUAL_STRING("bridge1/hassio/zone3/attributes", doc["json_attributes_topic"]);
  TEST_ASSERT_FALSE(doc.containsKey("device_class"));
  TEST_ASSERT_EQUAL_STRING("bridge1/LWT", doc["availability_topic"]);
  TEST_ASSERT_EQUAL_STRING("ON", doc["payload_available"]);
  TEST_ASSERT_EQUAL_STRING("OFF", doc["payload_not_available"]);
  TEST_ASSERT_EQUAL_STRING("bridge1", doc["device"]["identifiers"][0]);
  TEST_ASSERT_EQUAL_STRING("Paradox alarm", doc["device"]["name"]);
  TEST_ASSERT_EQUAL_STRING("Paradox", doc["device"]["manufacturer"]);
  TEST_ASSERT_EQUAL_STRING("MG5050", doc["device"]["model"]);
  TEST_ASSERT_EQUAL_STRING("4.92 (build 4)", doc["device"]["sw_version"]);
  TEST_ASSERT_EQUAL_STRING("bridge1_bridge", doc["device"]["via_device"]);

  hass::zoneConfig(payload, sizeof(payload), kBridge, kPanel, 12, "bridge1/hassio/zone12", NULL, "smoke");
  TEST_ASSERT_FALSE(deserializeJson(doc, payload));
  TEST_ASSERT_EQUAL_STRING("smoke", doc["device_class"]);
  TEST_ASSERT_FALSE(doc.containsKey("json_attributes_topic"));
}

static void test_unknown_panel_firmware() {
  const hass::Device panel = {"bridge1", "Paradox alarm", "Paradox", "Paradox panel", NULL, "bridge1_bridge"};
  char payload[1024];
  hass::zoneConfig(payload, sizeof(payload), kBridge, panel, 1, "bridge1/hassio/zone1", NULL, NULL);
  StaticJsonDocument<1536> doc;
  TEST_ASSERT_FALSE(deserializeJson(doc, payload));
  TEST_ASSERT_FALSE(doc["device"].containsKey("sw_version"));
}

static void test_alarm_panel_config() {
  char payload[1024];
  TEST_ASSERT_TRUE(hass::alarmPanelConfig(payload, sizeof(payload), kBridge, kPanel, 0, "bridge1/hassio/Arm/0",
                                          "bridge1/in") > 0);
  StaticJsonDocument<2048> doc;
  TEST_ASSERT_FALSE(deserializeJson(doc, payload));
  TEST_ASSERT_EQUAL_STRING("Alarm", doc["name"]);
  TEST_ASSERT_EQUAL_STRING("bridge1_partition0", doc["unique_id"]);
  TEST_ASSERT_EQUAL_STRING("bridge1/hassio/Arm/0", doc["state_topic"]);
  TEST_ASSERT_EQUAL_STRING("bridge1/in", doc["command_topic"]);
  TEST_ASSERT_EQUAL_STRING("REMOTE_CODE", doc["code"]);
  TEST_ASSERT_TRUE(doc["code_arm_required"]);
  TEST_ASSERT_TRUE(doc["code_disarm_required"]);
  TEST_ASSERT_EQUAL_STRING("{\"password\":\"{{ code }}\",\"Command\":\"{{ action }}\",\"Subcommand\":\"0\"}",
                           doc["command_template"]);
  TEST_ASSERT_EQUAL_STRING("disarm", doc["payload_disarm"]);
  TEST_ASSERT_EQUAL_STRING("stay", doc["payload_arm_home"]);
  TEST_ASSERT_EQUAL_STRING("arm", doc["payload_arm_away"]);
  TEST_ASSERT_EQUAL_STRING("sleep", doc["payload_arm_night"]);
  TEST_ASSERT_EQUAL(3, doc["supported_features"].size());
  TEST_ASSERT_EQUAL_STRING("MG5050", doc["device"]["model"]);

  hass::alarmPanelConfig(payload, sizeof(payload), kBridge, kPanel, 1, "bridge1/hassio/Arm/1", "bridge1/in");
  TEST_ASSERT_FALSE(deserializeJson(doc, payload));
  TEST_ASSERT_EQUAL_STRING("Alarm partition 1", doc["name"]);
  TEST_ASSERT_NOT_NULL(strstr(doc["command_template"].as<const char*>(), "\"Subcommand\":\"1\""));
}

static void test_arm_user_sensor_config() {
  char payload[1024];
  TEST_ASSERT_TRUE(hass::armUserSensorConfig(payload, sizeof(payload), kBridge, kPanel, "bridge1/hassio/ArmUser") > 0);
  StaticJsonDocument<1536> doc;
  TEST_ASSERT_FALSE(deserializeJson(doc, payload));
  TEST_ASSERT_EQUAL_STRING("Last arm/disarm", doc["name"]);
  TEST_ASSERT_EQUAL_STRING("bridge1_last_arm_user", doc["unique_id"]);
  TEST_ASSERT_EQUAL_STRING("bridge1/hassio/ArmUser", doc["state_topic"]);
  TEST_ASSERT_EQUAL_STRING("bridge1/hassio/ArmUser", doc["json_attributes_topic"]);
  TEST_ASSERT_EQUAL_STRING("{{ value_json.text }}", doc["value_template"]);
  TEST_ASSERT_EQUAL_STRING("bridge1/LWT", doc["availability_topic"]);
}

static void test_connection_config() {
  char payload[1024];
  TEST_ASSERT_TRUE(hass::connectionConfig(payload, sizeof(payload), kBridge, kBridgeDevice) > 0);
  StaticJsonDocument<1536> doc;
  TEST_ASSERT_FALSE(deserializeJson(doc, payload));
  TEST_ASSERT_EQUAL_STRING("Connection", doc["name"]);
  TEST_ASSERT_EQUAL_STRING("bridge1_connection", doc["unique_id"]);
  TEST_ASSERT_EQUAL_STRING("bridge1/LWT", doc["state_topic"]);
  TEST_ASSERT_EQUAL_STRING("connectivity", doc["device_class"]);
  TEST_ASSERT_EQUAL_STRING("diagnostic", doc["entity_category"]);
  TEST_ASSERT_FALSE(doc.containsKey("availability_topic"));  // it must show OFF, not unavailable
  TEST_ASSERT_EQUAL_STRING("bridge1_bridge", doc["device"]["identifiers"][0]);
  TEST_ASSERT_EQUAL_STRING("Paradox bridge", doc["device"]["name"]);
  TEST_ASSERT_EQUAL_STRING("abc1234", doc["device"]["sw_version"]);
  TEST_ASSERT_FALSE(doc["device"].containsKey("via_device"));
}

static void test_too_small_buffer() {
  char payload[64];
  TEST_ASSERT_EQUAL(0, hass::zoneConfig(payload, sizeof(payload), kBridge, kPanel, 3, "bridge1/hassio/zone3", NULL, NULL));
  TEST_ASSERT_EQUAL_STRING("", payload);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_config_topic);
  RUN_TEST(test_zone_config);
  RUN_TEST(test_unknown_panel_firmware);
  RUN_TEST(test_alarm_panel_config);
  RUN_TEST(test_arm_user_sensor_config);
  RUN_TEST(test_connection_config);
  RUN_TEST(test_too_small_buffer);
  return UNITY_END();
}
