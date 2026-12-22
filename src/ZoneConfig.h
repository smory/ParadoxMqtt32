// How the bridge broadcasts each zone over MQTT: a user setting, separate from the panel's own zone definitions
// (see Zones.h). It decides only what the bridge publishes and announces to Home Assistant, so it needs no panel
// code.
//
// Per zone: whether it is broadcast at all, and which kind of sensor it is (for the Home Assistant device class).
// Global: which of a zone's attributes are published. Kept in /zoneconfig.json. Zone labels are not stored: they
// are learned from the panel's events and kept in RAM only, so a zone shows its label once it has sent an event
// since the last restart.
#ifndef ZONE_CONFIG_H
#define ZONE_CONFIG_H

#include <stdint.h>

#include <HassDiscovery.h>  // hass::ZoneAttributeSelection

namespace zonecfg {

// A zone's sensor kind, chosen in the portal. It sets the Home Assistant device class so the right icon shows.
// The panel's zone type says how a zone arms, not what the sensor is, so this can't be read from the panel.
// Auto uses the device class the zone type implies (paradox::zoneDeviceClass), if any.
enum class SensorKind : uint8_t {
  Auto = 0,
  Motion,
  Door,
  Window,
  Other,  // no device class
  Count,
};

}  // namespace zonecfg

// Give every zone its default (broadcast on, sensor kind Auto) and the attribute flags their default (all on),
// then read /zoneconfig.json where it has values. Call once at boot, after SPIFFS is mounted (loadSettings()).
void loadZoneConfig();

// True while the zone (1..kZoneCount) is broadcast over MQTT. Out-of-range zones: false.
bool zoneBroadcastEnabled(int zone);

// The zone's sensor kind.
zonecfg::SensorKind zoneSensorKind(int zone);

// Which zone attributes are published (global, the same for every zone).
hass::ZoneAttributeSelection zoneAttributeSelection();

// The Home Assistant device class for the zone, from its sensor kind, or from the zone type for Auto. NULL for
// none.
const char* zoneDeviceClass(int zone);

// The label last seen for the zone in an event; "" when none since boot. Kept in RAM only.
const char* zoneLabel(int zone);
// Remember a zone's label from an event (already trimmed UTF-8). Ignored for an out-of-range zone or empty label.
void noteZoneLabel(int zone, const char* label);

// Change the config in memory (for the portal). Call saveZoneConfig() afterwards to write the file.
void setZoneBroadcastEnabled(int zone, bool enabled);
void setZoneSensorKind(int zone, zonecfg::SensorKind kind);
void setZoneAttributeSelection(const hass::ZoneAttributeSelection& select);

// Write the current config to /zoneconfig.json. False when the file couldn't be written.
bool saveZoneConfig();

#endif
