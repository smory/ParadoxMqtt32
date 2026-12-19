// Requests to the panel: login, status, control (arm, disarm, bypass, PGM) and set date.
#ifndef PANEL_COMMANDS_H
#define PANEL_COMMANDS_H

#include "main.h"

// True while the panel session is open (after a login, until the panel logs the bridge off).
extern bool PanelConnected;

// Log in to the panel. ReplyTimeout means the panel didn't answer (worth one more try);
// ReplyError means it answered with an error, for example a wrong user code.
PanelReply doLogin(const paradox::UserCode& code);

// True when the session is open and was opened by this bridge with this code. The panel checks the
// code only at login, so a command with any other code must log in again.
bool sessionOpenWithCode(const paradox::UserCode& code);

// End the session and wait (up to PanelReplyTimeoutMs) for the panel's log-off event.
void closePanelSession();

// The session ended (log-off event, or the serial speed changed).
void panelSessionClosed();

// Read status block 0 / 1 and publish it (status/PanelStatus0 and status/ZoneStatus; status/N/PanelStatus1
// and the arm state).
void PanelStatus0();
void PanelStatus1();

// Set the panel clock from NTP.
void panelSetDate();

// Send an arm, disarm, bypass or PGM command. Never resent: bypass toggles.
void ControlPanel(const paradox::Command& data);

#endif
