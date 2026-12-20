#include "NetworkSetup.h"

#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <WiFi.h>

#include "Log.h"
#include "Mqtt.h"
#include "SetupPortal.h"
#include "SsdpResponder.h"

WebServer HTTP(80);

void setup_wifi(){
  joinWifi();

  trc(F("Setting Mqtt Server values"));
  trc(F("mqtt_server : "));
  trc(Mqtt_ServerAddress);
  trc(F("mqtt_server_port : "));
  trc(Mqtt_ServerPort);

  trc(F("Setting Mqtt Server connection"));
  unsigned int mqtt_port_x = atoi(Mqtt_ServerPort);
  client.setServer(Mqtt_ServerAddress, mqtt_port_x);

  reconnect();

  Debug.println(F("WiFi connected"));
  Debug.print("IP address:");
  Debug.println(WiFi.localIP());
  digitalWrite(LED_BUILTIN, HIGH);
}

// What SSDP shows (strings kept for as long as the responder runs)
static char ssdpUuid[40];
static char ssdpSerialNumber[20];
static char ssdpPresentationUrl[48];

static void startSsdpResponder(){
  uint64_t efuseMac = ESP.getEfuseMac();
  uint8_t mac[6];
  for (int i = 0; i < 6; i++)
  {
    mac[i] = (efuseMac >> (8 * i)) & 0xFF;
  }
  ssdp::formatUuid(ssdpUuid, sizeof(ssdpUuid), mac);
  snprintf(ssdpSerialNumber, sizeof(ssdpSerialNumber), "%s", WiFi.macAddress().c_str());
  snprintf(ssdpPresentationUrl, sizeof(ssdpPresentationUrl), "http://%s/index.html", WiFi.localIP().toString().c_str());

  ssdp::Device device = {};
  device.uuid = ssdpUuid;
  device.deviceType = "upnp:rootdevice";
  device.friendlyName = Hostname;
  device.presentationUrl = ssdpPresentationUrl;
  device.serialNumber = ssdpSerialNumber;
  device.modelName = "ESP32";
  device.modelNumber = firmware;
  device.modelUrl = "https://github.com/maragelis/ParadoxMqtt32";
  device.manufacturer = "PM ELECTRONICS";
  device.manufacturerUrl = "https://github.com/maragelis/";
  device.serverName = "Arduino/1.0";
  device.descriptionPath = "description.xml";
  device.httpPort = 80;
  startSsdp(device);
}

void StartSSDP(){
  if (WiFi.waitForConnectResult() == WL_CONNECTED) {
    Debug.printf("Starting HTTP...\n");

    HTTP.on("/description.xml", HTTP_GET, []() {
      HTTP.sendHeader("Access-Control-Allow-Origin", "*");
      HTTP.send(200, "text/xml", ssdpDescription());
    });
    HTTP.on("/", HTTP_GET, []() {
      HTTP.send(200, "text/plain", Hostname);
    });
    HTTP.begin();

    Debug.printf("Starting SSDP...\n");
    startSsdpResponder();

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
