// ParadoxMqtt32: bridges a Paradox alarm panel's serial bus to MQTT.
//
//   PanelLink      serial frames to and from the panel
//   PanelCommands  login, status, control and set date requests
//   PanelEvents    events from the panel, published on MQTT
//   ArmState       arm state for Home Assistant and HomeKit
//   Zones          which zones the panel uses (zone definitions, cached in /zones.json)
//   PanelInfo      panel model and firmware (from the login handshake, cached in /panel.json)
//   CommandHandler messages on the in topic
//   Discovery      Home Assistant MQTT discovery
//   Mqtt           broker connection and publishing
//   BridgeSettings settings the portal shows and /config.json keeps (MQTT broker)
//   Portal         the web portal: lock, pages and forms (PortalPages: its own pages; PortalAuth: its password)
//   DeviceCrypto   keys bound to this board, for what is kept secret on the flash
//   WifiLink       saved Wi-Fi network, setup access point, search for networks
//   NetworkSetup   start-up of Wi-Fi and MQTT, HTTP/mDNS, OTA
//   lib/ParadoxProtocol  frame layouts and parsing (unit tested: pio test -e native)
//   lib/PortalCore       the portal's logic and HTML, without Arduino (unit tested too)
#include <ArduinoOTA.h>
#include <SimpleTimer.h>
#include <WiFi.h>
#include <esp_ota_ops.h>

#include "main.h"
#include "ArmState.h"
#include "BridgeSettings.h"
#include "CommandHandler.h"
#include "DeviceCrypto.h"
#include "Discovery.h"
#include "Log.h"
#include "Mqtt.h"
#include "NetworkSetup.h"
#include "PanelEvents.h"
#include "PanelInfo.h"
#include "PanelLink.h"
#include "Portal.h"
#include "PortalAuth.h"
#include "Zones.h"

bool TRACE = 0;
bool OTAUpdate = 1;
bool SendEventDescriptions = 1;

static SimpleTimer timer;

// After an OTA update the bootloader starts the new firmware on trial: if the board restarts before the firmware
// is confirmed, the bootloader goes back to the firmware that ran before. The Arduino core would confirm it
// right at start. Returning true here leaves that to the end of setup(), so a firmware that crashes while
// starting, or can't get onto the network, doesn't lock the board out of the next OTA update.
extern "C" bool verifyRollbackLater() {
  return true;
}

static void onMqttMessage(char* topic, byte* payload, unsigned int length){
  if (strcmp(topic, root_topicIn) == 0)
  {
    handleInMessage(payload, length);
  }
  else
  {
    handleDiscoveryMessage(topic, payload, length);
  }
}

void setup() {
  SetupMqttTopics();
  pinMode(LED, OUTPUT);

  // Before the Wi-Fi interface exists: later the hostname isn't applied to it any more
  WiFi.setHostname(Hostname);
  WiFi.mode(WIFI_STA);

  // Must come before begin(): once the port runs, the receive buffer can't be resized.
  ParadoxSerial.setRxBufferSize(PanelRxBufferSize);
  ParadoxSerial.begin(9600, SERIAL_8N1, PanelRxPin, PanelTxPin);

  Debug.begin(9600, SERIAL_8N1);

  ParadoxSerial.flush(); // Clean up the serial buffer in case previous junk is there
  Debug.flush();
  Debug.println(firmware);

  trc(F("serial monitor is up"));
  serial_flush_buffer();

  trc(F("Loading settings"));
  loadSettings();
  loadZoneDefinitions();
  loadPanelInfo();

  client.setBufferSize(MqttBufferSize);
  client.setCallback(onMqttMessage);
  onMqttConnected = startDiscovery;
  setup_wifi();
  startHttpAndMdns();

  setupOta();
  trc("Finnished wifi setup");
  delay(1500);

  char readymsg[64];
  sprintf(readymsg, " {\"firmware\":\"SYSTEM %s\"} ", firmware);
  sendCharMQTT(root_topicStatus, readymsg, false);
  lastReconnectAttempt = 0;
  serial_flush_buffer();
  configTzTime(TZ_INFO, ntpServer);

  if (ArmStateRefresh > 0)
    timer.setInterval(ArmStateRefresh * 1000, sendArmStatus);

  sendMQTT(root_topicStatus, "{\"status\":\"System Ready\"}", false);
  if (!deviceCryptoWorks())
  {
    // The portal can't check or set a password and stays locked (see DeviceCrypto.h)
    sendMQTT(root_topicStatus, "{\"status\":\"Portal crypto self-test failed\"}", false);
  }
  else if (portalPasswordState() == portal::PasswordState::NotSet)
  {
    // Until one is set, anyone on the network can open the portal and set it
    sendMQTT(root_topicStatus, "{\"status\":\"Portal password not set\"}", false);
  }

  // On the network, with OTA updates running: keep this firmware (see verifyRollbackLater)
  esp_ota_mark_app_valid_cancel_rollback();
}

void loop() {
  // readFrame() checks each frame and resyncs by itself, so no flush is needed here
  if (ParadoxSerial.available() > 0)
  {
    readSerial();
  }
  if (OTAUpdate == 1)
  {
    ArduinoOTA.handle();
  }

  HTTP.handleClient();
  portalLoop();
  handleMqttKeepAlive();
  runPendingCommands();
  if (ArmStateRefresh > 0)
    timer.run();
}
