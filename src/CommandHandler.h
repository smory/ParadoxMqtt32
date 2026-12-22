// Messages on the in topic: settings ("trace=1", "ota=0" ...) and JSON commands for the panel.
#ifndef COMMAND_HANDLER_H
#define COMMAND_HANDLER_H

#include "main.h"

// A message on the in topic, as the MQTT client hands it over. It is only queued (and wiped from the client's
// buffer): the client's callback can be in the middle of an event being published or of a running command.
// Never traces the payload: commands carry the user code.
void handleInMessage(byte* payload, unsigned int length);

// Call from loop(), and only from there: runs the queued messages in order, and a command whose time has come
// (setdate waits for the next full minute). So a command never runs inside another one or inside the handling of
// a panel event. A call handles at most InQueueLength messages and leaves the rest to the next one, so the
// main loop gets its turn however fast messages arrive.
void runPendingCommands();

#endif
