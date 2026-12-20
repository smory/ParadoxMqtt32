// Messages on the in topic: settings ("trace=1", "ota=0" ...) and JSON commands for the panel.
#ifndef COMMAND_HANDLER_H
#define COMMAND_HANDLER_H

#include "main.h"

// A message on the in topic. Never traces the payload: commands carry the user code.
void handleInMessage(byte* payload, unsigned int length);

// Call from loop(): runs a command whose time has come (setdate waits for the next full minute).
void runPendingCommands();

#endif
