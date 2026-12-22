// Events from the panel (0xEx frames): zone, arm and trouble events, published on MQTT.
#ifndef PANEL_EVENTS_H
#define PANEL_EVENTS_H

#include "main.h"

// Read a frame that arrives outside a command (main loop) and handle it if it is an event.
void readSerial();

// Handle the event frame in inData.
void answer_E0();

// Publish every known zone's attributes again with the current selection (see ZoneConfig): for the portal to
// apply a change at once, without waiting for the next event. Zones not seen since boot are left for their next
// event; switched-off zones are cleared by publishDiscovery().
void republishZoneAttributes();

#endif
