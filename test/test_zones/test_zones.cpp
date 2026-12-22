// Tests for lib/ZoneCore. They run on the computer: pio test -e native
#include <ArduinoJson.h>
#include <ZoneLabels.h>
#include <ZoneSettings.h>
#include <string.h>
#include <string>
#include <unity.h>

void setUp() {}
void tearDown() {}

using zonecore::SensorKind;

// ---- ZoneSettings: sensor kinds

static void test_sensor_kind_numbers_never_change() {
  // They are in /zoneconfig.json on the boards
  TEST_ASSERT_EQUAL(0, static_cast<int>(SensorKind::NotSpecified));
  TEST_ASSERT_EQUAL(1, static_cast<int>(SensorKind::Motion));
  TEST_ASSERT_EQUAL(2, static_cast<int>(SensorKind::Door));
  TEST_ASSERT_EQUAL(3, static_cast<int>(SensorKind::Window));
  TEST_ASSERT_EQUAL(4, static_cast<int>(SensorKind::Other));
}

static void test_sensor_kind_names() {
  TEST_ASSERT_EQUAL_STRING("Not specified", zonecore::sensorKindName(SensorKind::NotSpecified));
  TEST_ASSERT_EQUAL_STRING("Motion", zonecore::sensorKindName(SensorKind::Motion));
  TEST_ASSERT_EQUAL_STRING("Door", zonecore::sensorKindName(SensorKind::Door));
  TEST_ASSERT_EQUAL_STRING("Window", zonecore::sensorKindName(SensorKind::Window));
  TEST_ASSERT_EQUAL_STRING("Other", zonecore::sensorKindName(SensorKind::Other));
  TEST_ASSERT_NULL(zonecore::sensorKindName(SensorKind::Count));
}

static void test_sensor_device_class() {
  // Not specified: by the zone type, if that tells
  TEST_ASSERT_EQUAL_STRING("smoke", zonecore::sensorDeviceClass(SensorKind::NotSpecified, "smoke"));
  TEST_ASSERT_NULL(zonecore::sensorDeviceClass(SensorKind::NotSpecified, NULL));
  // A chosen kind counts, whatever the zone type says
  TEST_ASSERT_EQUAL_STRING("motion", zonecore::sensorDeviceClass(SensorKind::Motion, NULL));
  TEST_ASSERT_EQUAL_STRING("door", zonecore::sensorDeviceClass(SensorKind::Door, "smoke"));
  TEST_ASSERT_EQUAL_STRING("window", zonecore::sensorDeviceClass(SensorKind::Window, NULL));
  TEST_ASSERT_NULL(zonecore::sensorDeviceClass(SensorKind::Other, "smoke"));
  TEST_ASSERT_NULL(zonecore::sensorDeviceClass(SensorKind::Count, "smoke"));
}

static void test_parse_sensor_kind() {
  SensorKind kind = SensorKind::Door;
  TEST_ASSERT_TRUE(zonecore::parseSensorKind("0", &kind));
  TEST_ASSERT_TRUE(kind == SensorKind::NotSpecified);
  TEST_ASSERT_TRUE(zonecore::parseSensorKind("4", &kind));
  TEST_ASSERT_TRUE(kind == SensorKind::Other);
  TEST_ASSERT_TRUE(zonecore::parseSensorKind("03", &kind));
  TEST_ASSERT_TRUE(kind == SensorKind::Window);

  // Anything else isn't a kind, and leaves the kind as it was: no value turns into "not specified" by mistake
  const char* const bad[] = {"", "5", "99999999999999999999", "-1", "1.5", " 1", "1 ", "motion", "0x1"};
  for (const char* text : bad) {
    kind = SensorKind::Door;
    TEST_ASSERT_FALSE_MESSAGE(zonecore::parseSensorKind(text, &kind), text);
    TEST_ASSERT_TRUE(kind == SensorKind::Door);
  }
  TEST_ASSERT_FALSE(zonecore::parseSensorKind(NULL, &kind));
}

// ---- ZoneSettings: the settings and their file

static std::string settingsJson(const zonecore::Settings& settings) {
  JsonDocument json;
  zonecore::settingsToJson(settings, json);
  std::string text;
  serializeJson(json, text);
  return text;
}

static zonecore::Settings settingsFrom(const char* text) {
  JsonDocument json;
  deserializeJson(json, text);
  return zonecore::settingsFromJson(json);
}

static void test_default_settings_change_nothing() {
  zonecore::Settings settings = zonecore::defaultSettings();
  for (int i = 0; i < paradox::kZoneCount; i++) {
    TEST_ASSERT_TRUE(settings.broadcast[i]);
    TEST_ASSERT_TRUE(settings.kind[i] == SensorKind::NotSpecified);
  }
  TEST_ASSERT_TRUE(settings.attributes.label);
  TEST_ASSERT_TRUE(settings.attributes.zoneType);
  TEST_ASSERT_TRUE(settings.attributes.zoneTypeFriendly);
  // Only what differs from the defaults is in the file
  TEST_ASSERT_EQUAL_STRING("{\"attr\":[1,1,1],\"off\":[],\"kind\":[]}", settingsJson(settings).c_str());
}

static void test_settings_as_json() {
  zonecore::Settings settings = zonecore::defaultSettings();
  settings.broadcast[2] = false;   // zone 3
  settings.broadcast[31] = false;  // zone 32
  settings.kind[0] = SensorKind::Door;
  settings.kind[4] = SensorKind::Other;
  settings.attributes = {false, true, false};
  TEST_ASSERT_EQUAL_STRING("{\"attr\":[0,1,0],\"off\":[3,32],\"kind\":[[1,2],[5,4]]}", settingsJson(settings).c_str());
}

static void test_settings_round_trip() {
  zonecore::Settings settings = zonecore::defaultSettings();
  settings.broadcast[0] = false;
  settings.broadcast[9] = false;
  settings.kind[9] = SensorKind::Motion;
  settings.kind[31] = SensorKind::Window;
  settings.attributes = {true, false, false};

  zonecore::Settings read = settingsFrom(settingsJson(settings).c_str());
  for (int i = 0; i < paradox::kZoneCount; i++) {
    TEST_ASSERT_EQUAL(settings.broadcast[i], read.broadcast[i]);
    TEST_ASSERT_TRUE(settings.kind[i] == read.kind[i]);
  }
  TEST_ASSERT_TRUE(read.attributes.label);
  TEST_ASSERT_FALSE(read.attributes.zoneType);
  TEST_ASSERT_FALSE(read.attributes.zoneTypeFriendly);
}

static void test_settings_from_a_file_with_gaps_or_nonsense() {
  // Nothing in it: the defaults
  zonecore::Settings settings = settingsFrom("{}");
  TEST_ASSERT_EQUAL_STRING(settingsJson(zonecore::defaultSettings()).c_str(), settingsJson(settings).c_str());
  settings = settingsFrom("not json");
  TEST_ASSERT_EQUAL_STRING(settingsJson(zonecore::defaultSettings()).c_str(), settingsJson(settings).c_str());

  // Zones and kinds that don't exist are skipped, the rest counts
  settings = settingsFrom("{\"attr\":[0,0],\"off\":[0,33,-1,\"x\",7],\"kind\":[[0,1],[33,1],[2,5],[3,-1],[4,\"1\"],[6,3],7]}");
  TEST_ASSERT_EQUAL_STRING("{\"attr\":[1,1,1],\"off\":[7],\"kind\":[[6,3]]}", settingsJson(settings).c_str());

  // The wrong shape altogether
  settings = settingsFrom("{\"attr\":1,\"off\":{\"3\":true},\"kind\":\"door\"}");
  TEST_ASSERT_EQUAL_STRING(settingsJson(zonecore::defaultSettings()).c_str(), settingsJson(settings).c_str());
}

// ---- ZoneLabels

static void test_labels_start_empty() {
  zonecore::Labels labels;
  zonecore::clearLabels(labels);
  TEST_ASSERT_EQUAL_STRING("", zonecore::labelOf(labels, 1));
  TEST_ASSERT_EQUAL_STRING("", zonecore::labelOf(labels, 32));
  TEST_ASSERT_EQUAL_STRING("", zonecore::labelOf(labels, 0));
  TEST_ASSERT_EQUAL_STRING("", zonecore::labelOf(labels, 33));
}

static void test_learn_label() {
  zonecore::Labels labels;
  zonecore::clearLabels(labels);
  TEST_ASSERT_TRUE(zonecore::learnLabel(labels, 3, "Zone A"));
  TEST_ASSERT_EQUAL_STRING("Zone A", zonecore::labelOf(labels, 3));
  // The same again: nothing to save
  TEST_ASSERT_FALSE(zonecore::learnLabel(labels, 3, "Zone A"));
  // Renamed on the panel
  TEST_ASSERT_TRUE(zonecore::learnLabel(labels, 3, "Zone B"));
  TEST_ASSERT_EQUAL_STRING("Zone B", zonecore::labelOf(labels, 3));
  TEST_ASSERT_TRUE(zonecore::learnLabel(labels, 3, "Zone"));
  TEST_ASSERT_EQUAL_STRING("Zone", zonecore::labelOf(labels, 3));

  // An event without a label doesn't take the label away
  TEST_ASSERT_FALSE(zonecore::learnLabel(labels, 3, ""));
  TEST_ASSERT_FALSE(zonecore::learnLabel(labels, 3, NULL));
  TEST_ASSERT_EQUAL_STRING("Zone", zonecore::labelOf(labels, 3));

  // No such zone
  TEST_ASSERT_FALSE(zonecore::learnLabel(labels, 0, "Zone A"));
  TEST_ASSERT_FALSE(zonecore::learnLabel(labels, 33, "Zone A"));
  TEST_ASSERT_EQUAL_STRING("", zonecore::labelOf(labels, 1));
  TEST_ASSERT_EQUAL_STRING("", zonecore::labelOf(labels, 32));
}

static void test_too_long_label_is_cut_at_a_character() {
  zonecore::Labels labels;
  zonecore::clearLabels(labels);
  // The longest a panel label can get: 16 characters of 2 bytes
  std::string longest;
  for (int i = 0; i < 16; i++) {
    longest += "\xC3\xA1";  // "á"
  }
  TEST_ASSERT_TRUE(zonecore::learnLabel(labels, 1, longest.c_str()));
  TEST_ASSERT_EQUAL_STRING(longest.c_str(), zonecore::labelOf(labels, 1));

  // One byte more would cut the next character in two: it goes as a whole
  std::string longer = "a" + longest;
  TEST_ASSERT_TRUE(zonecore::learnLabel(labels, 2, longer.c_str()));
  std::string expected = longer.substr(0, 31);  // "a" and 15 whole characters
  TEST_ASSERT_EQUAL_STRING(expected.c_str(), zonecore::labelOf(labels, 2));
  // The same label again is still the same
  TEST_ASSERT_FALSE(zonecore::learnLabel(labels, 2, longer.c_str()));
  // The neighbour is untouched
  TEST_ASSERT_EQUAL_STRING("", zonecore::labelOf(labels, 3));
}

static void test_labels_round_trip() {
  zonecore::Labels labels;
  zonecore::clearLabels(labels);
  zonecore::learnLabel(labels, 3, "Zone \"A\"");
  zonecore::learnLabel(labels, 32, "Z\xC3\xB3na B");

  JsonDocument json;
  zonecore::labelsToJson(labels, json);
  std::string text;
  serializeJson(json, text);
  TEST_ASSERT_EQUAL_STRING("{\"labels\":[[3,\"Zone \\\"A\\\"\"],[32,\"Z\xC3\xB3na B\"]]}", text.c_str());

  zonecore::Labels read;
  memset(&read, 'x', sizeof(read));  // whatever was there before goes
  JsonDocument parsed;
  TEST_ASSERT_FALSE(deserializeJson(parsed, text));
  zonecore::labelsFromJson(parsed, read);
  TEST_ASSERT_EQUAL_MEMORY(&labels, &read, sizeof(labels));
}

static void test_labels_from_a_file_with_nonsense() {
  zonecore::Labels labels;
  JsonDocument json;
  deserializeJson(json, "{\"labels\":[[0,\"none\"],[33,\"none\"],[4],[5,6],\"x\",[7,\"Zone C\"]]}");
  zonecore::labelsFromJson(json, labels);
  for (int zone = 1; zone <= paradox::kZoneCount; zone++) {
    TEST_ASSERT_EQUAL_STRING(zone == 7 ? "Zone C" : "", zonecore::labelOf(labels, zone));
  }

  JsonDocument empty;
  zonecore::labelsFromJson(empty, labels);
  TEST_ASSERT_EQUAL_STRING("", zonecore::labelOf(labels, 7));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_sensor_kind_numbers_never_change);
  RUN_TEST(test_sensor_kind_names);
  RUN_TEST(test_sensor_device_class);
  RUN_TEST(test_parse_sensor_kind);
  RUN_TEST(test_default_settings_change_nothing);
  RUN_TEST(test_settings_as_json);
  RUN_TEST(test_settings_round_trip);
  RUN_TEST(test_settings_from_a_file_with_gaps_or_nonsense);
  RUN_TEST(test_labels_start_empty);
  RUN_TEST(test_learn_label);
  RUN_TEST(test_too_long_label_is_cut_at_a_character);
  RUN_TEST(test_labels_round_trip);
  RUN_TEST(test_labels_from_a_file_with_nonsense);
  return UNITY_END();
}
