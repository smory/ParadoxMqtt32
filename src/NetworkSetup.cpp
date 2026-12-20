#include "NetworkSetup.h"

#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <FS.h>
#include <SPIFFS.h>
#include <WiFi.h>
#include <WiFiManager.h>

#include "Log.h"
#include "Mqtt.h"
#include "SsdpResponder.h"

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
    JsonDocument json;

    json["mqtt_server"] = Mqtt_ServerAddress;
    json["mqtt_port"] = Mqtt_ServerPort;
    json["mqtt_user"] = Mqtt_Username;
    json["mqtt_password"] = Mqtt_Password;

    File configFile = SPIFFS.open("/config.json", "w");
    if (!configFile) {
      trc(F("failed to open config file for writing"));
    }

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
        JsonDocument json;
        auto deserializeError = deserializeJson(json, buf.get(), size);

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
