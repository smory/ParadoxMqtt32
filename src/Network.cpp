#include "Network.h"

#include <ArduinoOTA.h>
#include <ESP32SSDP.h>
#include <ESPmDNS.h>
#include <FS.h>
#include <SPIFFS.h>
#include <WiFi.h>
#include <WiFiManager.h>

#include "CommandHandler.h"
#include "Log.h"
#include "Mqtt.h"
#include "PanelLink.h"

WebServer HTTP(80);

static bool shouldSaveConfig = false;

static void saveConfigCallback () {
  trc(F("Should save config"));
  shouldSaveConfig = true;
}

void setup_wifi(){
  WiFiManagerParameter custom_mqtt_server("server", "mqtt server", Mqtt_ServerAddress, 40);
  WiFiManagerParameter custom_mqtt_port("port", "mqtt port", Mqtt_ServerPort, 6);
  WiFiManagerParameter custom_MqttUserName("Username", "mqtt Username", Mqtt_Username, 40);
  WiFiManagerParameter custom_MqttUserPassword("Password", "mqtt Password", Mqtt_Password, 40);

  WiFiManager wifiManager;

  if (strcmp(Mqtt_ServerPort, "") == 0 || strcmp(Mqtt_ServerAddress, "") == 0)
  {
    trc(F("Resetting wifiManager"));
    WiFi.disconnect();
    wifiManager.resetSettings();
    ESP.restart();
    delay(1000);
  }
  else
  {
    trc(F("values ar no null "));
  }

  wifiManager.setSaveConfigCallback(saveConfigCallback);
  wifiManager.setConfigPortalTimeout(180);

  wifiManager.addParameter(&custom_mqtt_server);
  wifiManager.addParameter(&custom_mqtt_port);
  wifiManager.addParameter(&custom_MqttUserName);
  wifiManager.addParameter(&custom_MqttUserPassword);

  if (!wifiManager.autoConnect(Hostname, "configParadox32")) {
    trc(F("failed to connect and hit timeout"));
    digitalWrite(LED_BUILTIN, HIGH);
    delay(3000);
    //reset and try again, or maybe put it to deep sleep
    ESP.restart();
    delay(5000);
  }
  trc(F("connected...yeey :)"));

  strcpy(Mqtt_ServerAddress, custom_mqtt_server.getValue());
  strcpy(Mqtt_ServerPort, custom_mqtt_port.getValue());
  strcpy(Mqtt_Username, custom_MqttUserName.getValue());
  strcpy(Mqtt_Password, custom_MqttUserPassword.getValue());

  //save the custom parameters to FS
  if (shouldSaveConfig) {
    trc(F("saving config"));
    DynamicJsonDocument json(256);

    json["mqtt_server"] = Mqtt_ServerAddress;
    json["mqtt_port"] = Mqtt_ServerPort;
    json["mqtt_user"] = Mqtt_Username;
    json["mqtt_password"] = Mqtt_Password;

    File configFile = SPIFFS.open("/config.json", "w");
    if (!configFile) {
      trc(F("failed to open config file for writing"));
    }

    serializeJson(json, ParadoxSerial);
    serializeJson(json, configFile);
    configFile.close();
  }

  trc(F("Setting Mqtt Server values"));
  trc(F("mqtt_server : "));
  trc(Mqtt_ServerAddress);
  trc(F("mqtt_server_port : "));
  trc(Mqtt_ServerPort);

  trc(F("Setting Mqtt Server connection"));
  unsigned int mqtt_port_x = atoi(Mqtt_ServerPort);
  client.setServer(Mqtt_ServerAddress, mqtt_port_x);
  client.setCallback(callback);

  reconnect();

  Debug.println(F("WiFi connected"));
  Debug.print("IP address:");
  Debug.println(WiFi.localIP());
  digitalWrite(LED_BUILTIN, HIGH);
}

void mountfs(){
  if (SPIFFS.begin(true)) {
    trc(F("mounted file system"));
    if (SPIFFS.exists("/config.json")) {
      trc(F("reading config file"));
      File configFile = SPIFFS.open("/config.json", "r");
      if (configFile) {
        trc(F("opened config file"));
        size_t size = configFile.size();
        // Allocate a buffer to store contents of the file.
        std::unique_ptr<char[]> buf(new char[size]);

        configFile.readBytes(buf.get(), size);
        DynamicJsonDocument json(1024);
        auto deserializeError = deserializeJson(json, buf.get(), size);

        serializeJson(json, ParadoxSerial);
        if (!deserializeError) {
          trc(F("\nparsed json"));

          strcpy(Mqtt_ServerAddress, json["mqtt_server"]);
          strcpy(Mqtt_ServerPort, json["mqtt_port"]);
          strcpy(Mqtt_Username, json["mqtt_user"]);
          strcpy(Mqtt_Password, json["mqtt_password"]);
        } else {
          trc(F("failed to load json config"));
        }
      }
    }
    else
    {
      trc(F("File /config.json doesnt exist"));
    }
  } else {
    trc(F("failed to mount FS"));
  }
}

void StartSSDP(){
  if (WiFi.waitForConnectResult() == WL_CONNECTED) {
    Debug.printf("Starting HTTP...\n");

    HTTP.on("/description.xml", HTTP_GET, []() {
      SSDP.schema(HTTP.client());
    });
    HTTP.on("/", HTTP_GET, []() {
      HTTP.send(200, "text/plain", Hostname);
    });
    HTTP.begin();

    Debug.printf("Starting SSDP...\n");
    SSDP.setSchemaURL(F("description.xml"));
    SSDP.setDeviceType(F("upnp:rootdevice"));
    SSDP.setHTTPPort(80);
    SSDP.setName(Hostname);
    SSDP.setSerialNumber(WiFi.macAddress());
    SSDP.setURL(String("http://") + WiFi.localIP().toString().c_str() + "/index.html");
    SSDP.setModelName(F("ESP32"));
    SSDP.setModelNumber(firmware);
    SSDP.setModelURL(F("https://github.com/maragelis/ParadoxMqtt32"));
    SSDP.setManufacturer(F("PM ELECTRONICS"));
    SSDP.setManufacturerURL(F("https://github.com/maragelis/"));
    SSDP.begin();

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
