// Tests for lib/HassDiscovery. They run on the computer: pio test -e native
#include <ArduinoJson.h>
#include <HassDiscovery.h>
#include <string.h>
#include <unity.h>

void setUp() {}
void tearDown() {}

static const hass::Device kDevice = {"bridge1", "Paradox alarm", "Paradox panel", "TEST_1", "bridge1/LWT"};

static void test_config_topic() {
  char topic[96];
  hass::configTopic(topic, sizeof(topic), "homeassistant", "binary_sensor", "bridge1", "zone3");
  TEST_ASSERT_EQUAL_STRING("homeassistant/binary_sensor/bridge1/zone3/config", topic);
}

static void test_zone_config() {
  char payload[1024];
  TEST_ASSERT_TRUE(hass::zoneConfig(payload, sizeof(payload), kDevice, 3, "bridge1/hassio/zone3", NULL) > 0);
  StaticJsonDocument<1024> doc;
  TEST_ASSERT_FALSE(deserializeJson(doc, payload));
  TEST_ASSERT_EQUAL_STRING("Zone 3", doc["name"]);
  TEST_ASSERT_EQUAL_STRING("bridge1_zone3", doc["unique_id"]);
  TEST_ASSERT_EQUAL_STRING("bridge1/hassio/zone3", doc["state_topic"]);
  TEST_ASSERT_EQUAL_STRING("ON", doc["payload_on"]);
  TEST_ASSERT_EQUAL_STRING("OFF", doc["payload_off"]);
  TEST_ASSERT_FALSE(doc.containsKey("device_class"));
  TEST_ASSERT_EQUAL_STRING("bridge1/LWT", doc["availability_topic"]);
  TEST_ASSERT_EQUAL_STRING("ON", doc["payload_available"]);
  TEST_ASSERT_EQUAL_STRING("OFF", doc["payload_not_available"]);
  TEST_ASSERT_EQUAL_STRING("bridge1", doc["device"]["identifiers"][0]);
  TEST_ASSERT_EQUAL_STRING("Paradox alarm", doc["device"]["name"]);
  TEST_ASSERT_EQUAL_STRING("TEST_1", doc["device"]["sw_version"]);

  hass::zoneConfig(payload, sizeof(payload), kDevice, 12, "bridge1/hassio/zone12", "smoke");
  TEST_ASSERT_FALSE(deserializeJson(doc, payload));
  TEST_ASSERT_EQUAL_STRING("smoke", doc["device_class"]);
}

static void test_alarm_panel_config() {
  char payload[1024];
  TEST_ASSERT_TRUE(hass::alarmPanelConfig(payload, sizeof(payload), kDevice, 0, "bridge1/hassio/Arm/0", "bridge1/in") > 0);
  StaticJsonDocument<1536> doc;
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

  hass::alarmPanelConfig(payload, sizeof(payload), kDevice, 1, "bridge1/hassio/Arm/1", "bridge1/in");
  TEST_ASSERT_FALSE(deserializeJson(doc, payload));
  TEST_ASSERT_EQUAL_STRING("Alarm partition 1", doc["name"]);
  TEST_ASSERT_NOT_NULL(strstr(doc["command_template"].as<const char*>(), "\"Subcommand\":\"1\""));
}

static void test_arm_user_sensor_config() {
  char payload[1024];
  TEST_ASSERT_TRUE(hass::armUserSensorConfig(payload, sizeof(payload), kDevice, "bridge1/hassio/ArmUser") > 0);
  StaticJsonDocument<1024> doc;
  TEST_ASSERT_FALSE(deserializeJson(doc, payload));
  TEST_ASSERT_EQUAL_STRING("Last arm/disarm", doc["name"]);
  TEST_ASSERT_EQUAL_STRING("bridge1_last_arm_user", doc["unique_id"]);
  TEST_ASSERT_EQUAL_STRING("bridge1/hassio/ArmUser", doc["state_topic"]);
  TEST_ASSERT_EQUAL_STRING("bridge1/hassio/ArmUser", doc["json_attributes_topic"]);
  TEST_ASSERT_EQUAL_STRING("{{ value_json.text }}", doc["value_template"]);
  TEST_ASSERT_EQUAL_STRING("bridge1/LWT", doc["availability_topic"]);
}

static void test_too_small_buffer() {
  char payload[64];
  TEST_ASSERT_EQUAL(0, hass::zoneConfig(payload, sizeof(payload), kDevice, 3, "bridge1/hassio/zone3", NULL));
  TEST_ASSERT_EQUAL_STRING("", payload);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_config_topic);
  RUN_TEST(test_zone_config);
  RUN_TEST(test_alarm_panel_config);
  RUN_TEST(test_arm_user_sensor_config);
  RUN_TEST(test_too_small_buffer);
  return UNITY_END();
}
