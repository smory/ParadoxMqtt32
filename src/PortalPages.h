// The portal's own pages:
//   Status    what the bridge is doing (read only)
//   Setup     only on the setup access point: portal password (while none is set), Wi-Fi and all settings in one
//             form, so a new board is set up in one go
//   Wi-Fi     the network to join
//   MQTT ...  one page per page of settings in BridgeSettings.cpp
//   Zones     which zones are broadcast, and as what
//   Settings  how the portal is reached (HTTP, HTTPS) and the certificate for HTTPS
//   Password  set or change the portal password
// More pages: see Portal.h.
#ifndef PORTAL_PAGES_H
#define PORTAL_PAGES_H

// Start the portal: the portal password and the pages. Call after deviceCryptoBegin(), loadSettings() and
// loadPortalCertificate(), before the web servers begin (see PortalServers.h).
void startPortal();

#endif
