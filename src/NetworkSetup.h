// Wi-Fi with the WiFiManager setup portal, the saved MQTT settings, HTTP/SSDP/mDNS and OTA updates.
#ifndef NETWORK_SETUP_H
#define NETWORK_SETUP_H

#include <WebServer.h>

#include "main.h"

extern WebServer HTTP;

// Mount SPIFFS and load the MQTT settings from /config.json.
void mountfs();

// Join Wi-Fi (opening the setup portal when needed), save portal settings and connect to MQTT
// (set the MQTT callback before).
void setup_wifi();

// HTTP server (/ and /description.xml), SSDP and mDNS.
void StartSSDP();

// Over-the-air updates (handled in loop() while OTAUpdate is on).
void setupOta();

#endif
