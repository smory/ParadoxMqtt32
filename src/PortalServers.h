// The web servers the portal answers on: HTTP on port 80 and HTTPS on port 443.
//
// Which of them are on is a setting (the Settings page of the portal; see BridgeSettings.cpp), with one rule:
// never both off, because the portal is the only way to change it back. The same rule holds when HTTPS is the
// only one switched on but can't run: then HTTP answers after all (see lib/PortalCore/PortalAccess.h). The
// Status page and the status topic say so. On the setup access point the portal is on HTTP only.
//
// While HTTP is switched off, its port stays open for one thing: it sends a browser that asks for
// http://<bridge> on to https://<bridge>. Nothing of the portal is answered there.
//
// HTTPS needs a certificate and its key (see PortalCertificate.h). An HTTPS connection takes about 40 KB of
// memory while it lasts; the servers handle one connection at a time each.
#ifndef PORTAL_SERVERS_H
#define PORTAL_SERVERS_H

#include <PortalAccess.h>

// The two switches, as the settings keep them (portal::kCheckboxOn or portal::kCheckboxOff)
extern char portalHttpOn[2];
extern char portalHttpsOn[2];

// Start the servers. Call when the bridge is on its network, or has become the setup access point; after
// startPortal(), loadSettings() and loadPortalCertificate().
void startPortalServers();

// Call often: takes the browsers' requests.
void handlePortalServers();

// How the portal is reached since startPortalServers().
const portal::Access& portalAccess();
// True when the settings switch HTTPS on, whether it runs or not.
bool portalHttpsWanted();

#endif
