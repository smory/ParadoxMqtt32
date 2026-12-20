// The setup portal (WiFiManager). When the bridge can't join Wi-Fi, or a required setting is empty, it opens the
// access point <Hostname> (password PortalPassword in main.h) with the portal at http://192.168.4.1. The portal
// has the Wi-Fi settings, a field for every setting in BridgeSettings, and the pages added with addPortalPage().
//
// Adding a page, before joinWifi() runs:
//
//   static void handleBridgePage(WebServer& server){
//     sendPortalPage(server, "Bridge", "<p>Firmware " firmware "</p>");
//   }
//   ...
//   addPortalPage("/bridge", "Bridge", handleBridgePage);
//
// The page gets a button in the portal menu, after "Configure WiFi". Its handler can read the request
// (server.arg(), server.method()) and must answer it, usually with sendPortalPage(). Paths of WiFiManager's own
// pages (/, /wifi, /0wifi, /wifisave, /info, /param, /paramsave, /restart, /exit, /close, /erase, /status,
// /update, /u) can't be used.
#ifndef SETUP_PORTAL_H
#define SETUP_PORTAL_H

#include <WebServer.h>

typedef void (*PortalPageHandler)(WebServer& server);

// Add a page at path with a menu button labelled title. The strings must stay valid. False when the page can't
// be added (too many pages, or the portal is running).
bool addPortalPage(const char* path, const char* title, PortalPageHandler handler);

// Answer a portal request with a page in the portal's style: its head, body (HTML) and a Back button.
void sendPortalPage(WebServer& server, const char* title, const String& body);

// Join Wi-Fi with the saved network, or open the portal when that fails or a required setting is empty.
// Saves the settings when the portal changed them. Restarts the board when the portal times out unused
// (PortalTimeoutSeconds in main.h).
void joinWifi();

#endif
