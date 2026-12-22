// What the bridge knows of each zone from the panel's events (whether it is open, and its label), and the zone
// topics it publishes from that:
//   <Hostname>/hassio/zone<N>             "ON" (open) or "OFF", retained
//   <Hostname>/hassio/zone<N>/attributes  the zone's label and type, retained (see hass::zoneAttributes())
//   <Hostname>/HomeKit/zone<N>            not retained; with the zone's label while labels are published
// (see hassZoneTopic() for the topics with usePartitions).
//
// A zone that is switched off on the portal's Zones page (ZoneConfig.h) is published on none of them, and what
// the broker retains of it is removed. The bridge still follows it, so it is back with its state and its label
// the moment it is switched on again.
//
// The panel sends a zone's label only with the zone's events. The bridge keeps the last one of every zone in
// /zonelabels.json, so the labels are known after a restart too.
#ifndef ZONE_STATE_H
#define ZONE_STATE_H

#include "main.h"

// Load the labels seen before (call after mounting SPIFFS).
void loadZoneLabels();

// Call often from the main loop: writes the labels to the flash when an event brought a new one (a handful of
// times in the life of a panel). Not while the event is handled: that can be in the middle of a command to the
// panel, whose reply shouldn't have to wait for the flash.
void saveNewZoneLabels();

// A zone opened or closed (the panel's events 1 and 0). label: as the event has it, "" when it has none.
void handleZoneEvent(int zone, int partition, bool open, const String& label);

// Publish again what the brokers retain of every zone, as it should be now: for a zone that is broadcast its
// state (once an event has shown it since the start) and its attributes, for any other zone nothing (an empty
// retained message, which removes what was there). Call when a broker connects, and when the zone settings or
// the zone definitions changed.
void publishZoneTopics();

// The zone's label; "" as long as the bridge hasn't seen it.
const char* zoneLabel(int zone);

#endif
