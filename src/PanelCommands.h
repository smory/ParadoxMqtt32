// Requests to the panel: login, status, control (arm, disarm, bypass, PGM) and set date.
#ifndef PANEL_COMMANDS_H
#define PANEL_COMMANDS_H

#include "main.h"

// True while the panel session is open (after a login, until the panel logs the bridge off).
extern bool PanelConnected;

// Log in to the panel. ReplyTimeout means the panel didn't answer; ReplyError means it answered with an error,
// for example a wrong user code. Unless ReplyOk, the session is forgotten (PanelConnected false).
// When the panel doesn't answer the start of the login (no code in it), that part is sent once more. The frame with
// the code is sent once only. Don't call it again after a failure: a lost reply may have been a rejected code.
PanelReply doLogin(const paradox::UserCode& code);

// True when the session is open and was opened by this bridge with this code. The panel checks the
// code only at login, so a command with any other code must log in again.
bool sessionOpenWithCode(const paradox::UserCode& code);

// Forget the session, so the next command logs in again and the panel checks its code. Nothing is sent:
// the panel refuses the close frame (reply 0x71, "requested command failed") and keeps the session, but it
// checks the code of every login, also while a session is open.
void forgetPanelSession();

// The session ended (log-off event, or the serial speed changed).
void panelSessionClosed();

// The panel sent its "Software log on" event (48/2).
void panelLogOnEventReceived();

// Read 32 bytes of panel memory (EEPROM, or RAM from paradox::kRamStatusBase) and wait for the reply.
// Reading changes nothing, so when no reply comes it is asked once more. ReplyOk: the reply is in inData,
// its data in bytes 4-35.
PanelReply readMemory(uint16_t address);

// Read status block 0 / 1 and publish it (status/PanelStatus0 with troubles and voltages, and status/ZoneStatus;
// status/N/PanelStatus1 and the arm state).
void PanelStatus0();
void PanelStatus1();

// Set the panel clock from NTP, now (the setdate command waits for the next full minute first, see CommandHandler).
// Publishes "Panel clock set" or the problem on the status topic.
void panelSetDate();

// Send an arm, disarm, bypass or PGM command. Never resent: bypass toggles.
void ControlPanel(const paradox::Command& data);

#endif
