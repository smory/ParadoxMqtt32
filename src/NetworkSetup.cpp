#include "NetworkSetup.h"

#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <WiFi.h>

#include "Log.h"
#include "Mqtt.h"
#include "Portal.h"
#include "PortalAuth.h"
#include "PortalPages.h"
#include "WifiLink.h"

WebServer HTTP(80);

// Be the setup access point until the portal saved something (which restarts the bridge), or until nobody has
// used the portal for a while: then restart to try the saved network again. Never returns.
static void runSetupAccessPoint(){
  // Without a saved network there is nothing to try again: wait for the setup, however long it takes
  bool retrySavedNetwork = wifiNetworkSaved();
  startSetupAccessPoint();
  searchWifiNetworks();
  HTTP.begin();
  uint32_t openedAt = millis();
  for (;;)
  {
    HTTP.handleClient();
    portalLoop();
    bool unused = millis() - openedAt > PortalTimeoutSeconds * 1000UL && portalIdleMs() > PortalTimeoutSeconds * 1000UL;
    if (retrySavedNetwork && unused && !portalSession().unlocked(millis()))
    {
      trc(F("Setup access point not used, restarting"));
      delay(1000);
      ESP.restart();
    }
  }
}

void setup_wifi(){
  startPortal(HTTP);

  if (!wifiNetworkSaved() || !joinSavedWifi(WifiJoinTimeoutSeconds * 1000UL))
  {
    trc(F("Not on Wi-Fi, opening the setup access point"));
    runSetupAccessPoint();
  }
  trc(F("connected...yeey :)"));

  trc(F("Setting Mqtt Server values"));
  trc(F("mqtt_server : "));
  trc(Mqtt_ServerAddress);
  trc(F("mqtt_server_port : "));
  trc(Mqtt_ServerPort);

  trc(F("Setting Mqtt Server connection"));
  unsigned int mqtt_port_x = atoi(Mqtt_ServerPort);
  client.setServer(Mqtt_ServerAddress, mqtt_port_x);

  // One try now. When it fails, the loop keeps trying (handleMqttKeepAlive), and the portal stays reachable to
  // correct the broker's settings.
  reconnect();

  Debug.println(F("WiFi connected"));
  Debug.print("IP address:");
  Debug.println(WiFi.localIP());
  digitalWrite(LED_BUILTIN, HIGH);
}

void startHttpAndMdns(){
  if (WiFi.waitForConnectResult() == WL_CONNECTED) {
    Debug.printf("Starting HTTP...\n");

    // All requests go to the portal (see Portal.h), attached in setup_wifi()
    HTTP.begin();

    if (!MDNS.begin(Hostname)) {
      trc(F("Error setting up MDNS responder!"));
      while (1) {
        delay(1000);
      }
    }
    trc(F("mDNS responder started"));

    // Add service to MDNS-SD
    MDNS.addService("http", "tcp", 80);

    trc(F("Ready!\n"));
  }
}

void setupOta(){
  ArduinoOTA.setHostname(Hostname);
  ArduinoOTA.setTimeout(60*1000);
  ArduinoOTA
    .onStart([]() {
      String type;
      if (ArduinoOTA.getCommand() == U_FLASH)
        type = "sketch";
      else // U_SPIFFS
        type = "filesystem";

      // NOTE: if updating SPIFFS this would be the place to unmount SPIFFS using SPIFFS.end()
      Debug.println("Start updating " + type);
    })
    .onEnd([]() {
      Debug.println("\nEnd");
    })
    .onProgress([](unsigned int progress, unsigned int total) {
    })
    .onError([](ota_error_t error) {
      Serial.printf("Error[%u]: ", error);
      if (error == OTA_AUTH_ERROR) Debug.println("Auth Failed");
      else if (error == OTA_BEGIN_ERROR) Debug.println("Begin Failed");
      else if (error == OTA_CONNECT_ERROR) Debug.println("Connect Failed");
      else if (error == OTA_RECEIVE_ERROR) Debug.println("Receive Failed");
      else if (error == OTA_END_ERROR) Debug.println("End Failed");
    });

  ArduinoOTA.begin();
}
