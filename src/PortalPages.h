// The portal's own pages:
//   Status    what the bridge is doing (read only)
//   Setup     only on the setup access point: portal password (while none is set), Wi-Fi and all settings in one
//             form, so a new board is set up in one go
//   Wi-Fi     the network to join
//   MQTT ...  one page per page of settings in BridgeSettings.cpp
//   Zones     which zones are broadcast, and as what
//   Users     who may send commands with a one-time code instead of a panel code (UsersPage.h)
//   Password  set or change the portal password
// More pages: see Portal.h.
#ifndef PORTAL_PAGES_H
#define PORTAL_PAGES_H

#include <WebServer.h>

// Start the portal on the web server: the portal password, the portal itself and its pages.
// Call after deviceCryptoBegin() and loadSettings(), before the web server begins.
void startPortal(WebServer& server);

#endif
