// ParadoxMqtt32: bridges a Paradox alarm panel's serial bus to MQTT.
//
//   PanelLink      serial frames to and from the panel
//   PanelCommands  login, status, control and set date requests
//   PanelEvents    events from the panel, published on MQTT
//   ArmState       arm state for Home Assistant and HomeKit
//   Zones          which zones the panel uses (zone definitions, cached in /zones.json)
//   ZoneConfig     the zone settings of the portal's Zones page (/zoneconfig.json): which zones are broadcast
//   ZoneState      each zone's state and label from the events, and the zone topics published from them
//   PanelInfo      panel model and firmware (from the login handshake, cached in /panel.json)
//   CommandHandler messages on the in topic
//   BridgeUsers    the bridge's users (/users.json): commands with a one-time code instead of a panel code
//   Discovery      Home Assistant MQTT discovery
//   Mqtt           broker connections (unencrypted and over TLS) and publishing
//   BrokerCertificate  the certificates the encrypted broker's is checked against
//   BridgeSettings settings the portal shows and /config.json keeps (MQTT brokers; logins sealed)
//   Portal         the web portal: lock, pages and forms (PortalPages: its own pages; PortalAuth: its password;
//                  UsersPage: the page of the bridge's users)
//   DeviceCrypto   keys bound to this board, for what is kept secret on the flash
//   WifiLink       saved Wi-Fi network, setup access point, search for networks
//   NetworkSetup   start-up of Wi-Fi and MQTT, HTTP/mDNS, OTA
//   lib/ParadoxProtocol  frame layouts and parsing (unit tested: pio test -e native)
//   lib/PortalCore       the portal's logic and HTML, without Arduino (unit tested too)
//   lib/MqttCore         the logic of the broker connections, without Arduino (unit tested too)
//   lib/ZoneCore         the zone settings and learned labels with their file formats (unit tested too)
//   lib/UserCore         one-time codes (TOTP), the users and the check of a command's code (unit tested too)
#include <ArduinoOTA.h>
#include <SimpleTimer.h>
#include <WiFi.h>
#include <esp_ota_ops.h>

#include "main.h"
#include "ArmState.h"
#include "BridgeSettings.h"
#include "BridgeUsers.h"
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
#include "ZoneConfig.h"
#include "ZoneState.h"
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

// A broker is connected. What this publishes reaches only that broker (see onMqttConnected).
static void onBrokerConnected(){
  startDiscovery();
  // After the discovery messages: Home Assistant has then dropped the zones that are switched off before their
  // topics are emptied
  publishZoneTopics();
  // The arm state may have changed while the broker was away: what it retains would stay wrong until the next
  // change
  sendArmStatus();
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

  // The board's key first: the saved MQTT logins are sealed with it. (Wi-Fi is switched on above: the random
  // number generator needs the radio.)
  deviceCryptoBegin();
  trc(F("Loading settings"));
  loadSettings();
  loadZoneDefinitions();
  loadZoneConfig();
  loadZoneLabels();
  loadPanelInfo();
  loadUsers();

  mqttBegin(onMqttMessage);
  onMqttConnected = onBrokerConnected;
  setup_wifi();
  startHttpAndMdns();

  setupOta();
  trc("Finnished wifi setup");
  delay(1500);

  char readymsg[64];
  sprintf(readymsg, " {\"firmware\":\"SYSTEM %s\"} ", firmware);
  sendCharMQTT(root_topicStatus, readymsg, false);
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

  if (settingsHaveUnreadableSecrets())
  {
    sendMQTT(root_topicStatus, "{\"status\":\"A saved MQTT login can't be read on this board\"}", false);
  }

  if (updatePasswordUnreadable())
  {
    sendMQTT(root_topicStatus, "{\"status\":\"The saved update password can't be read: OTA updates are off\"}", false);
  }
  else if (otaPassword[0] == 0)
  {
    // Until one is set, anyone on the network can flash the board
    sendMQTT(root_topicStatus, "{\"status\":\"OTA updates have no password\"}", false);
  }

  if (usersFileUnreadable())
  {
    // Neither the users nor whether commands with a panel code were switched off are known
    sendMQTT(root_topicStatus,
             "{\"status\":\"The saved users can't be read: no command runs until the portal's Users page is saved\"}",
             false);
  }
  else if (unreadableUserCount() > 0)
  {
    sendMQTT(root_topicStatus, "{\"status\":\"A saved user can't be read on this board\"}", false);
  }

  // On the network, with OTA updates running: keep this firmware (see verifyRollbackLater)
  esp_ota_mark_app_valid_cancel_rollback();

  // Only now that this firmware stays: the firmware before it can't read a sealed login, so after a rollback
  // the bridge would be off MQTT until the login is entered again. (Settings saved in the portal before this
  // point, on the setup access point, are sealed at once: there is no other way to write them.)
  if (settingsHavePlainSecrets())
  {
    sendMQTT(root_topicStatus,
             sealStoredSecrets() ? "{\"status\":\"MQTT login is now kept encrypted\"}"
                                 : "{\"status\":\"MQTT login couldn't be encrypted, it stays as plain text\"}",
             false);
  }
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
  saveNewZoneLabels();
  if (ArmStateRefresh > 0)
    timer.run();
}
