// Network start-up: Wi-Fi and MQTT, then HTTP/mDNS and OTA updates.
//
// The bridge joins the Wi-Fi network it has saved. When it has none, or can't join it within
// WifiJoinTimeoutSeconds, it becomes the setup access point instead: <Hostname> with AccessPointPassword (main.h),
// the portal at http://192.168.4.1 (see Portal.h). There it stays until the portal saved the settings, or, when a
// network is saved, until the portal wasn't used for PortalTimeoutSeconds; then it restarts and tries again.
#ifndef NETWORK_SETUP_H
#define NETWORK_SETUP_H

#include <WebServer.h>

#include "main.h"

extern WebServer HTTP;

// Start the portal, join Wi-Fi (or become the setup access point, see above) and try to connect to MQTT
// (call deviceCryptoBegin(), loadSettings() and mqttBegin() before).
void setup_wifi();

// HTTP server (the portal) and mDNS (<Hostname>.local).
void startHttpAndMdns();

// The password an update over Wi-Fi (OTA) has to know: a setting of the portal's Updates page (see
// BridgeSettings), kept sealed. Empty: updates need none, and anyone on the network can flash the board.
extern char otaPassword[65];

// Over-the-air updates (handled in loop() while OTAUpdate is on), with the password above. They are not
// started at all while a password is saved that this board can't read (updatePasswordUnreadable()): open
// updates would be the wrong answer to that.
void setupOta();

#endif
