// Messages on the in topic: settings ("trace=1", "ota=0" ...) and JSON commands for the panel.
#ifndef COMMAND_HANDLER_H
#define COMMAND_HANDLER_H

#include "main.h"

// MQTT callback for all subscribed topics. Handles the in topic; never traces its payload (commands carry
// the user code).
void callback(char* topic, byte* payload, unsigned int length);

#endif
