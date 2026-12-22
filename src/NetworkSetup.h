// Network start-up: Wi-Fi and MQTT, then the portal's web servers, mDNS and OTA updates.
//
// The bridge joins the Wi-Fi network it has saved. When it has none, or can't join it within
// WifiJoinTimeoutSeconds, it becomes the setup access point instead: <Hostname> with AccessPointPassword (main.h),
// the portal at http://192.168.4.1 (see Portal.h). There it stays until the portal saved the settings, or, when a
// network is saved, until the portal wasn't used for PortalTimeoutSeconds; then it restarts and tries again.
#ifndef NETWORK_SETUP_H
#define NETWORK_SETUP_H

#include "main.h"

// Start the portal, join Wi-Fi (or become the setup access point, see above) and try to connect to MQTT
// (call deviceCryptoBegin(), loadSettings(), loadPortalCertificate() and mqttBegin() before).
void setup_wifi();

// The portal's web servers (HTTP, HTTPS or both: see PortalServers.h) and mDNS (<Hostname>.local).
void startHttpAndMdns();

// Over-the-air updates (handled in loop() while OTAUpdate is on).
void setupOta();

#endif
