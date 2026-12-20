// Panel model and firmware, taken from the login handshake and cached in /panel.json, so they are known at boot
// without a login (Home Assistant device info).
#ifndef PANEL_INFO_H
#define PANEL_INFO_H

#include <ParadoxPanel.h>

#include "main.h"

bool panelInfoKnown();
const paradox::PanelInfo& panelInfo();

// Load the cached info (call after mounting SPIFFS).
void loadPanelInfo();

// Store the info from the panel's reply to the start frame; saved when it changed.
void rememberPanelInfo(const uint8_t* startReply);

// True once after the info changed (then clears), to announce it again.
bool takePanelInfoChanged();

#endif
