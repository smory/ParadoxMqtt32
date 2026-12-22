#include "ZoneSettings.h"

namespace zonecore {

namespace {

struct KindInfo {
  const char* name;
  const char* deviceClass;  // NULL: none of its own
};

// In the order of SensorKind's numbers
const KindInfo kKinds[] = {
    {"Not specified", NULL},
    {"Motion", "motion"},
    {"Door", "door"},
    {"Window", "window"},
    {"Other", NULL},
};
const size_t kKindCount = sizeof(kKinds) / sizeof(kKinds[0]);
static_assert(kKindCount == static_cast<size_t>(SensorKind::Count), "every sensor kind needs its entry");

bool validZone(int zone) {
  return zone >= 1 && zone <= paradox::kZoneCount;
}

}  // namespace

const char* sensorKindName(SensorKind kind) {
  size_t index = static_cast<size_t>(kind);
  return index < kKindCount ? kKinds[index].name : NULL;
}

const char* sensorDeviceClass(SensorKind kind, const char* zoneTypeClass) {
  if (kind == SensorKind::NotSpecified) {
    return zoneTypeClass;
  }
  size_t index = static_cast<size_t>(kind);
  return index < kKindCount ? kKinds[index].deviceClass : NULL;
}

bool parseSensorKind(const char* text, SensorKind* kind) {
  if (text == NULL || text[0] == 0) {
    return false;
  }
  size_t number = 0;
  for (const char* at = text; *at != 0; at++) {
    if (*at < '0' || *at > '9') {
      return false;
    }
    number = number * 10 + static_cast<size_t>(*at - '0');
    if (number >= kKindCount) {
      return false;
    }
  }
  *kind = static_cast<SensorKind>(number);
  return true;
}

Settings defaultSettings() {
  Settings settings;
  for (int i = 0; i < paradox::kZoneCount; i++) {
    settings.broadcast[i] = true;
    settings.kind[i] = SensorKind::NotSpecified;
  }
  settings.attributes = {true, true, true};
  return settings;
}

void settingsToJson(const Settings& settings, JsonDocument& json) {
  JsonArray attributes = json["attr"].to<JsonArray>();
  attributes.add(settings.attributes.label ? 1 : 0);
  attributes.add(settings.attributes.zoneType ? 1 : 0);
  attributes.add(settings.attributes.zoneTypeFriendly ? 1 : 0);

  JsonArray off = json["off"].to<JsonArray>();
  JsonArray kinds = json["kind"].to<JsonArray>();
  for (int i = 0; i < paradox::kZoneCount; i++) {
    if (!settings.broadcast[i]) {
      off.add(i + 1);
    }
    if (settings.kind[i] != SensorKind::NotSpecified) {
      JsonArray entry = kinds.add<JsonArray>();
      entry.add(i + 1);
      entry.add(static_cast<int>(settings.kind[i]));
    }
  }
}

Settings settingsFromJson(JsonVariantConst json) {
  Settings settings = defaultSettings();

  JsonArrayConst attributes = json["attr"].as<JsonArrayConst>();
  if (attributes.size() == 3) {
    settings.attributes.label = attributes[0].as<int>() != 0;
    settings.attributes.zoneType = attributes[1].as<int>() != 0;
    settings.attributes.zoneTypeFriendly = attributes[2].as<int>() != 0;
  }
  for (JsonVariantConst entry : json["off"].as<JsonArrayConst>()) {
    int zone = entry.as<int>();
    if (validZone(zone)) {
      settings.broadcast[zone - 1] = false;
    }
  }
  for (JsonArrayConst entry : json["kind"].as<JsonArrayConst>()) {
    int zone = entry[0].as<int>();
    int kind = entry[1] | -1;  // -1: not a number
    if (validZone(zone) && kind >= 0 && kind < static_cast<int>(SensorKind::Count)) {
      settings.kind[zone - 1] = static_cast<SensorKind>(kind);
    }
  }
  return settings;
}

}  // namespace zonecore
