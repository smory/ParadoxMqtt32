// What the user chose for the zones on the portal's Zones page: which zones the bridge broadcasts, what kind of
// sensor each one is, and which attributes go out with every zone. The bridge keeps them in /zoneconfig.json
// (src/ZoneConfig).
#ifndef ZONE_SETTINGS_H
#define ZONE_SETTINGS_H

#include <stddef.h>
#include <stdint.h>

#include <ArduinoJson.h>
#include <HassDiscovery.h>  // hass::ZoneAttributeSelection
#include <ParadoxStatus.h>  // paradox::kZoneCount

namespace zonecore {

// What kind of sensor a zone is. It sets the zone's device class in Home Assistant, so the right icon shows.
// The panel can't tell: its zone type says how a zone arms, not what is wired to it.
//
// The numbers are saved in /zoneconfig.json and posted by the portal's form: add a new kind before Count, and
// never change a number.
enum class SensorKind : uint8_t {
  // Nobody said what the sensor is. The zone then gets the device class its zone type on the panel implies, if
  // any: that tells for fire, gas, heat, water, freeze and panic zones, never for motion sensors, doors or windows.
  NotSpecified = 0,
  Motion = 1,
  Door = 2,
  Window = 3,
  Other = 4,  // no device class
  Count,
};

// The kind's name for the portal: "Not specified", "Motion" ... NULL for Count and beyond.
const char* sensorKindName(SensorKind kind);

// The Home Assistant device class of a zone of this kind, NULL for none. zoneTypeClass: the class the panel's
// zone type implies (paradox::zoneDeviceClass), which a kind that isn't specified uses; may be NULL.
const char* sensorDeviceClass(SensorKind kind, const char* zoneTypeClass);

// Read a kind from its number as the portal's form posts it ("0" to "4", digits only). False for anything else;
// kind is then as it was.
bool parseSensorKind(const char* text, SensorKind* kind);

struct Settings {
  // By zone number - 1
  bool broadcast[paradox::kZoneCount];  // false: the bridge publishes nothing of the zone's opening and closing
  SensorKind kind[paradox::kZoneCount];
  // The same for every zone
  hass::ZoneAttributeSelection attributes;
};

// Every zone broadcast, no kind specified, every attribute published: how the bridge worked before it had these
// settings.
Settings defaultSettings();

// As JSON: {"attr":[1,1,1],"off":[3,7],"kind":[[2,1],[5,3]]}. "attr": the label, the zone type, the zone type's
// name. "off": the zones that aren't broadcast. "kind": zone and kind, for the zones whose kind is specified.
void settingsToJson(const Settings& settings, JsonDocument& json);

// The defaults, with what the JSON says on top. What it doesn't say, or says about a zone or a kind that doesn't
// exist, stays at the default.
Settings settingsFromJson(JsonVariantConst json);

}  // namespace zonecore

#endif
