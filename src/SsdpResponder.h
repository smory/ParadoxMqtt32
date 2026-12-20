// SSDP responder (UPnP discovery): answers searches and announces the bridge, so Windows lists it under Network.
// The messages are in lib/SsdpProtocol (unit tested).
#ifndef SSDP_RESPONDER_H
#define SSDP_RESPONDER_H

#include <Arduino.h>
#include <SsdpProtocol.h>

// Start once Wi-Fi is connected. The device's strings must stay valid while it runs.
void startSsdp(const ssdp::Device& device);

// Call from loop(): reads searches, sends the replies that are due and repeats the announcement.
void handleSsdp();

// The device description XML, for the HTTP server. Empty before startSsdp().
String ssdpDescription();

#endif
