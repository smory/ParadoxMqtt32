// Wi-Fi: the saved network, the setup access point and the search for networks.
//
// The Wi-Fi driver keeps the network (name and password) in the NVS flash partition, where a firmware update
// leaves it alone.
#ifndef WIFI_LINK_H
#define WIFI_LINK_H

#include <PortalHtml.h>

// The network the bridge joins at start. out (at least 33 bytes) gets "" when none is saved.
void savedWifiNetwork(char* out, size_t outSize);
bool wifiNetworkSaved();

// Join the saved network. False when that didn't work within timeoutMs.
bool joinSavedWifi(uint32_t timeoutMs);

// Choose the network for the next start. An empty password is for an open network. It is only remembered here:
// writing it to the driver cuts a running connection, so writeWifiNetworkForNextStart() does that, just before
// the restart, when the browser has its answer.
void setWifiNetworkForNextStart(const char* ssid, const char* password);
void writeWifiNetworkForNextStart();
// Drop a choice that wasn't written yet: the next start joins the saved network.
void forgetWifiNetworkForNextStart();

// Become the setup access point: <Hostname> with AccessPointPassword (main.h), the bridge at 192.168.4.1. There,
// every host name leads to the bridge, so phones offer the portal as soon as they have joined.
void startSetupAccessPoint();
// True from startSetupAccessPoint() on (it ends with a restart).
bool inSetupMode();

// Search for networks. Takes a few seconds, and the bridge is off its network meanwhile. The result (the
// strongest networks, each name once) stays in memory until forgetWifiNetworksFound().
void searchWifiNetworks();
// NULL when no search was done since the last forgetWifiNetworksFound().
const portal::WifiNetwork* wifiNetworksFound(size_t* count);
void forgetWifiNetworksFound();

#endif
