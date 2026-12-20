// The portal's own pages:
//   Status    what the bridge is doing (read only)
//   Setup     only on the setup access point: portal password (while none is set), Wi-Fi and all settings in one
//             form, so a new board is set up in one go
//   Wi-Fi     the network to join
//   MQTT ...  one page per group of settings in BridgeSettings.cpp
//   Password  set or change the portal password
// More pages: see Portal.h.
#ifndef PORTAL_PAGES_H
#define PORTAL_PAGES_H

#include <WebServer.h>

// Start the portal on the web server: the board's key, the portal password, the portal itself and its pages.
// Call after loadSettings() and after Wi-Fi is switched on, before the web server begins.
void startPortal(WebServer& server);

#endif
