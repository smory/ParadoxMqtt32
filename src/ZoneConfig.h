// The zone settings from the portal's Zones page (lib/ZoneCore/ZoneSettings.h), kept in /zoneconfig.json: which
// zones the bridge broadcasts, what kind of sensor each one is, and which attributes go out with every zone.
// They are the user's choice, apart from the panel's own zone definitions (see Zones.h), and decide only what the
// bridge publishes, so they need nothing from the panel.
//
// Unlike the broker settings (BridgeSettings.h), these are used from the moment they are saved, without a
// restart: saveZoneConfig() replaces them in one step, and after it the zone topics and the discovery messages
// are published again (publishZoneTopics(), publishDiscovery()).
#ifndef ZONE_CONFIG_H
#define ZONE_CONFIG_H

#include <ZoneSettings.h>

// Read /zoneconfig.json; without it, the defaults (every zone broadcast). Call once at start, after SPIFFS is
// mounted (loadSettings()).
void loadZoneConfig();

// The settings in use.
const zonecore::Settings& zoneConfig();

// Write the settings to /zoneconfig.json and, once they are written, use them. False when the file couldn't be
// written: then nothing changed, neither the file nor the settings in use.
bool saveZoneConfig(const zonecore::Settings& next);

// True while the bridge broadcasts the zone. Also for a zone number the settings don't cover (not 1..kZoneCount):
// such a zone can't be switched off.
bool zoneBroadcastEnabled(int zone);

// True while the zones' labels are published: the Label box of the Zones page. It counts for every topic that
// carries a zone's label, not only for the zone's attributes: the panel's events on the out topic and the
// HomeKit zone topic leave the label out as well.
bool zoneLabelsPublished();

// The zone's Home Assistant device class: from its sensor kind, and while that isn't specified from the panel's
// zone type. NULL for none.
const char* zoneDeviceClass(int zone);

#endif
