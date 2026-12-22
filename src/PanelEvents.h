// Events from the panel (0xEx frames): zone, arm and trouble events, published on MQTT.
#ifndef PANEL_EVENTS_H
#define PANEL_EVENTS_H

#include "main.h"

// Read a frame that arrives outside a command (main loop) and handle it if it is an event.
void readSerial();

// Handle the event frame in inData.
void answer_E0();

#endif
