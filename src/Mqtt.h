// MQTT: the connections to the brokers, the topics and publishing.
//
// The bridge can hold two connections, each switched on in the portal (see BridgeSettings):
//   - an unencrypted one: MQTT over TCP, usually port 1883
//   - an encrypted one: MQTT over TLS, usually port 8883. The bridge sends nothing before it has checked the
//     broker's certificate: against the certificates in the settings (a self-signed certificate, or the
//     certificate of the authority that signed the broker's), or without any against the public certificate
//     authorities built into the firmware. The certificate must be made for the server's name or address (or
//     for the name in the settings). There is no way to switch these checks off.
// Each has its own server, port and login; the encrypted one can use the unencrypted one's login instead.
//
// With both on, both are equal: what the bridge publishes goes to every connected broker, and commands are
// taken from both. They may lead to the same broker (to move from one port to the other without a gap). For
// that case:
//   - a message that arrives over both connections is handled once (see lib/MqttCore/MqttLinks.h);
//   - when one connection breaks, the broker publishes that connection's last will, "OFF" on the LWT topic,
//     although the bridge is still there. The bridge listens on that topic and publishes "ON" again.
#ifndef MQTT_H
#define MQTT_H

#include "main.h"

// <Hostname>/status, /out, /in, /hassio/Arm, /hassio, /HomeKit, /hassio/ArmUser and /LWT
extern char root_topicStatus[50];
extern char root_topicOut[50];
extern char root_topicIn[50];
extern char root_topicHassioArm[50];
extern char root_topicHassio[50];
extern char root_topicArmHomekit[50];
extern char root_topicArmUser[50];
extern char LWT[50];

// The settings of one connection (see BridgeSettings): the defaults from main.h, then the values from
// /config.json, as they were when the bridge started. What the portal saves is used from the next start.
struct MqttBrokerSettings {
  char enabled[2];     // "1": the bridge uses this connection
  char server[254];    // a host name has at most 253 characters (hosted brokers have long ones)
  char port[6];
  char user[129];      // sealed in /config.json: at most portal::kSealedTextMaxLength
  char password[129];
};
extern MqttBrokerSettings mqttPlainSettings;
extern MqttBrokerSettings mqttTlsSettings;
// "1": the encrypted connection logs in with the unencrypted connection's user name and password
extern char mqttTlsSameLogin[2];
// What the encrypted broker's certificate is checked against, as PEM text; empty for the public authorities
extern char mqttTlsCertificates[MqttCertificateMaxLength + 1];
// The name the broker's certificate must be made for; empty for the server's name or address
extern char mqttTlsName[254];

// Called after every (re)connect to a broker, once LWT ON is published there and the in topic is subscribed.
// While it runs, mqttPublish() and mqttSubscribe() reach only that broker. May be NULL.
extern void (*onMqttConnected)();

void SetupMqttTopics();

// A message from a broker. The payload is the MQTT client's own buffer: copy what is needed before publishing.
typedef void (*MqttMessageHandler)(char* topic, byte* payload, unsigned int length);

// Set up the connections that the settings switch on. Call once at start, after loadSettings() and after
// Wi-Fi is switched on (the client IDs are made from the MAC address). onMessage gets every message once.
void mqttBegin(MqttMessageHandler onMessage);

// One try for every connection that is down, right now (when Wi-Fi is up). A try can take a few seconds.
void mqttConnectNow();

// Call often from the main loop: handles MQTT traffic, and tries to connect a connection that is down (one try
// per call, at the times in main.h). The bridge keeps running between tries, so OTA updates and the portal stay
// reachable while a broker is away.
void handleMqttKeepAlive();

// True while at least one broker is connected.
bool mqttConnected();

// Publish to every connected broker. False when none is connected or one didn't take the message.
bool mqttPublish(const char* topic, const char* payload, bool retain);
// Subscribe on every connected broker.
bool mqttSubscribe(const char* topic);

// The same with the incoming traffic handled first. Never tries to connect: that could take seconds in the
// middle of a command to the panel.
void sendMQTT(String topicNameSend, String dataStr, bool retain);
void sendCharMQTT(char* topic, char* data, bool retain);

// Home Assistant zone topic: <Hostname>/hassio/zone<N><suffix>, or <Hostname>/hassio/<partition>/zone<N><suffix>
// with usePartitions. suffix is "" for the state and "/attributes" for the zone label.
void hassZoneTopic(char* out, size_t outSize, int partition, int zone, const char* suffix);

// For the portal's Status page: the state of a connection. The texts stay valid until the next call for the
// same connection.
struct MqttBrokerStatus {
  const char* title;
  bool on;                  // switched on in the settings
  const char* server;
  const char* port;
  bool connected;
  const char* problem;      // why it isn't connected, "" when there is nothing to say
  const char* certificate;  // what the broker's certificate is checked against; NULL for the unencrypted one
  bool certificateWarning;  // ...and that expires within MqttCertificateWarnDays
};
size_t mqttBrokerCount();
MqttBrokerStatus mqttBrokerStatus(size_t index);

#endif
