// Network start-up: Wi-Fi (through the setup portal) and MQTT, then HTTP/mDNS and OTA updates.
#ifndef NETWORK_SETUP_H
#define NETWORK_SETUP_H

#include <WebServer.h>

#include "main.h"

extern WebServer HTTP;

// Join Wi-Fi (opening the setup portal when needed, see SetupPortal.h) and connect to MQTT
// (load the settings and set the MQTT callback before).
void setup_wifi();

// HTTP server (/ answers with the hostname) and mDNS (<Hostname>.local).
void startHttpAndMdns();

// Over-the-air updates (handled in loop() while OTAUpdate is on).
void setupOta();

#endif
