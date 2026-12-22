#include "Mqtt.h"

#include <NetworkClientSecure.h>
#include <PubSubClient.h>
#include <WiFi.h>
#include <esp_random.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509.h>
#include <psa/crypto.h>

#include <MqttLinks.h>
#include <MqttProblem.h>
#include <PortalForm.h>

#include "BrokerCertificate.h"
#include "Log.h"

// lib/MqttCore picks its sentences by these codes: they must be the libraries' own.
static_assert(mqttcore::kTlsCertificateRefused == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED, "TLS error code changed");
static_assert(mqttcore::kTlsFatalAlert == MBEDTLS_ERR_SSL_FATAL_ALERT_MESSAGE, "TLS error code changed");
static_assert(mqttcore::kTlsNoCommonVersion == MBEDTLS_ERR_SSL_BAD_PROTOCOL_VERSION, "TLS error code changed");
static_assert(mqttcore::kTlsHandshakeFailure == MBEDTLS_ERR_SSL_HANDSHAKE_FAILURE, "TLS error code changed");
static_assert(mqttcore::kTlsConnectionEnded == MBEDTLS_ERR_SSL_CONN_EOF, "TLS error code changed");
static_assert(mqttcore::kTlsInvalidRecord == MBEDTLS_ERR_SSL_INVALID_RECORD, "TLS error code changed");
static_assert(mqttcore::kTlsUnexpectedMessage == MBEDTLS_ERR_SSL_UNEXPECTED_MESSAGE, "TLS error code changed");
static_assert(mqttcore::kTlsConnectionReset == MBEDTLS_ERR_NET_CONN_RESET, "TLS error code changed");
static_assert(mqttcore::kTlsReceiveFailed == MBEDTLS_ERR_NET_RECV_FAILED, "TLS error code changed");
static_assert(mqttcore::kTlsOutOfMemory == PSA_ERROR_INSUFFICIENT_MEMORY, "TLS error code changed");
static_assert(mqttcore::kMqttNoAnswer == MQTT_CONNECTION_TIMEOUT, "MQTT client state changed");
static_assert(mqttcore::kMqttBadProtocol == MQTT_CONNECT_BAD_PROTOCOL, "MQTT client state changed");
static_assert(mqttcore::kMqttBadClientId == MQTT_CONNECT_BAD_CLIENT_ID, "MQTT client state changed");
static_assert(mqttcore::kMqttUnavailable == MQTT_CONNECT_UNAVAILABLE, "MQTT client state changed");
static_assert(mqttcore::kMqttBadCredentials == MQTT_CONNECT_BAD_CREDENTIALS, "MQTT client state changed");
static_assert(mqttcore::kMqttUnauthorized == MQTT_CONNECT_UNAUTHORIZED, "MQTT client state changed");

char root_topicStatus[50];
char root_topicOut[50];
char root_topicIn[50];
char root_topicHassioArm[50];
char root_topicHassio[50];
char root_topicArmHomekit[50];
char root_topicArmUser[50];
char LWT[50];

MqttBrokerSettings mqttPlainSettings;
MqttBrokerSettings mqttTlsSettings;
char mqttTlsSameLogin[2];
char mqttTlsCertificates[MqttCertificateMaxLength + 1];
char mqttTlsName[254];

void (*onMqttConnected)() = NULL;

namespace {

const mqttcore::RetryTimes kRetryTimes = {MqttRetryMs, MqttFastRetries, MqttSlowRetryMs, MqttSlowRetries,
                                          MqttSlowestRetryMs};
// How often the dates of the certificates in the settings are compared with the clock
const uint32_t kCertificateCheckMs = 60000;
// How often the status topic is told that they expire soon
const uint32_t kExpiryWarningMs = 24UL * 60 * 60 * 1000;

// One connection to a broker.
struct Link {
  Link(const char* title, MqttBrokerSettings& settings, bool secure, const char* idSuffix)
      : title(title), settings(settings), secure(secure), idSuffix(idSuffix) {}

  const char* const title;
  MqttBrokerSettings& settings;
  const bool secure;
  // Added to the MAC address for the client ID: two connections to one broker need different IDs, or the
  // broker ends the first when the second logs in.
  const char* const idSuffix;

  bool on = false;              // switched on in the settings
  Client* transport = NULL;
  PubSubClient mqtt;
  char clientId[32] = "";
  unsigned failures = 0;        // failed tries in a row
  uint32_t lastTryAt = 0;
  bool tried = false;
  char problem[160] = "";       // why the last try failed
  char certificateText[96] = "";
};

Link plainLink("MQTT broker (unencrypted)", mqttPlainSettings, false, "");
Link tlsLink("MQTT broker (encrypted)", mqttTlsSettings, true, "-tls");
Link* const links[] = {&plainLink, &tlsLink};
const size_t kLinkCount = sizeof(links) / sizeof(links[0]);

NetworkClient plainTransport;
// Made in mqttBegin() when the encrypted connection is on, and kept for good
NetworkClientSecure* secureTransport = NULL;

// The certificates in the settings that the encrypted broker's certificate is checked against
bool ownCertificates = false;       // the settings have some (otherwise: the public authorities)
bool certificatesReadable = false;
mqttcore::ValidityPeriod certificatePeriods[kMaxBrokerCertificates];  // when each of them is valid
size_t certificateCount = 0;
uint32_t lastCertificateCheckAt = 0;
bool expiryWarned = false;
uint32_t lastExpiryWarningAt = 0;

MqttMessageHandler messageHandler = NULL;
// Only used while both connections are on: with one, no message can arrive twice, and nothing of a message
// (not even a hash) has to be kept
bool bothOn = false;
mqttcore::DuplicateFilter duplicates(MqttDuplicateWindowMs);
// While not NULL, publishing and subscribing reach only this connection (see onMqttConnected)
Link* onlyLink = NULL;

void setProblem(Link& link, mqttcore::ConnectStep step, int code){
  mqttcore::describeConnectProblem(step, code, ownCertificates, link.problem, sizeof(link.problem));
}

bool reaches(Link& link){
  return link.on && (onlyLink == NULL || onlyLink == &link) && link.mqtt.connected();
}

// What is wrong with the certificates in the settings, if anything. Their dates count only once the clock is
// set. False (and nothing written) when they are fine.
bool certificateProblem(char* out, size_t outSize){
  if (!ownCertificates)
  {
    return false;
  }
  if (!certificatesReadable)
  {
    strlcpy(out, "The certificate in the settings can't be read. Paste it again on the MQTT page.", outSize);
    return true;
  }
  mqttcore::Moment now;
  if (!clockNow(&now))
  {
    return false;
  }
  mqttcore::Moment when;
  char date[11];
  switch (mqttcore::validityAt(certificatePeriods, certificateCount, now, &when))
  {
    case mqttcore::Validity::Expired:
      mqttcore::formatDate(when, date, sizeof(date));
      snprintf(out, outSize, "The certificate in the settings expired on %s. The broker needs a new one, and "
                             "the MQTT page too.", date);
      return true;
    case mqttcore::Validity::NotYetValid:
      mqttcore::formatDate(when, date, sizeof(date));
      snprintf(out, outSize, "The certificate in the settings is valid only from %s.", date);
      return true;
    case mqttcore::Validity::Valid:
      break;
  }
  return false;
}

// Open the connection to the broker: for the encrypted one including the TLS handshake, in which the broker's
// certificate is checked. False (with link.problem set) when that failed.
bool openTransport(Link& link){
  if (link.settings.server[0] == 0)
  {
    strlcpy(link.problem, "No server is set for this connection.", sizeof(link.problem));
    return false;
  }
  if (link.secure && certificateProblem(link.problem, sizeof(link.problem)))
  {
    return false;
  }
  IPAddress address;
  if (Network.hostByName(link.settings.server, address) != 1)
  {
    setProblem(link, mqttcore::ConnectStep::FindServer, 0);
    return false;
  }
  uint16_t port = (uint16_t)atoi(link.settings.port);
  if (!link.secure)
  {
    if (plainTransport.connect(address, port, MqttConnectTimeoutMs) != 1)
    {
      setProblem(link, mqttcore::ConnectStep::Open, 0);
      return false;
    }
    return true;
  }

  // The name the certificate must be made for: the one in the settings, else the server as it was entered
  const char* name = mqttTlsName[0] != 0 ? mqttTlsName : link.settings.server;
  // Without certificates of its own, the client uses the built-in authorities (see mqttBegin)
  const char* authorities = ownCertificates ? mqttTlsCertificates : NULL;
  if (secureTransport->connect(address, port, name, authorities, NULL, NULL) != 1)
  {
    char text[8];  // the library's own description isn't used
    setProblem(link, mqttcore::ConnectStep::Secure, secureTransport->lastError(text, sizeof(text)));
    return false;
  }
  return true;
}

// The MQTT login over the open connection.
bool logIn(Link& link){
  const MqttBrokerSettings& login =
      link.secure && portal::checkboxOn(mqttTlsSameLogin) ? mqttPlainSettings : link.settings;
  // No user name: log in as nobody. MQTT has no password without a user name.
  const char* user = login.user[0] != 0 ? login.user : NULL;
  const char* password = user != NULL && login.password[0] != 0 ? login.password : NULL;
  if (!link.mqtt.connect(link.clientId, user, password, LWT, 2, true, "OFF"))
  {
    setProblem(link, mqttcore::ConnectStep::LogIn, link.mqtt.state());
    return false;
  }
  return true;
}

// What every broker gets right after the login. Only this broker: the other one has had it.
void greet(Link& link){
  onlyLink = &link;
  link.mqtt.publish(LWT, "ON", true);
  if (link.mqtt.subscribe(root_topicIn))
  {
    trc(F("subscription OK to the in topic"));
  }
  link.mqtt.subscribe(LWT);  // see onLinkMessage()
  if (onMqttConnected != NULL)
  {
    onMqttConnected();
  }
  onlyLink = NULL;
}

bool tryConnect(Link& link){
  trc(String("Attempting MQTT connection: ") + link.title);
  bool connected = openTransport(link) && logIn(link);
  // The time to the next try counts from here, not from the start: a try that takes longer than that time
  // would otherwise be followed by the next one at once, and the rest of the bridge would get no turn.
  link.tried = true;
  link.lastTryAt = millis();
  if (connected)
  {
    trc(F("MQTT connected"));
    link.failures = 0;
    link.problem[0] = 0;
    greet(link);
    return true;
  }
  trc(String("failed: ") + link.problem);
  link.transport->stop();
  if (link.failures < UINT8_MAX)
  {
    link.failures++;
  }
  return false;
}

bool retryDue(const Link& link){
  return !link.tried || millis() - link.lastTryAt >= mqttcore::retryDelayMs(kRetryTimes, link.failures);
}

// A message from a broker.
void onLinkMessage(size_t index, char* topic, byte* payload, unsigned int length){
  Link& link = *links[index];
  if (strcmp(topic, LWT) == 0)
  {
    // "OFF" while this connection is up: the broker published the last will of the bridge's other connection,
    // which leads to the same broker and broke. The bridge is still there, so say so again. (Publishing reuses
    // the buffer the message is in: nothing of it is used after this.)
    if (length == 3 && memcmp(payload, "OFF", 3) == 0)
    {
      link.mqtt.publish(LWT, "ON", true);
    }
    return;
  }
  if (bothOn && duplicates.seenOnOtherLink((uint8_t)index, topic, payload, length, millis()))
  {
    trc(F("Message already handled over the other connection: dropped"));
    paradox::wipeMemory(payload, length);  // a command carries the user code
    return;
  }
  if (messageHandler != NULL)
  {
    // What handling it publishes is for every broker, also when it arrives while one broker is being greeted
    Link* greeted = onlyLink;
    onlyLink = NULL;
    messageHandler(topic, payload, length);
    onlyLink = greeted;
  }
}

// Incoming traffic of the connected brokers.
void pump(){
  for (Link* link : links)
  {
    if (link->on && link->mqtt.connected())
    {
      link->mqtt.loop();
    }
  }
}

// Now and then: compare the dates of the certificates in the settings with the clock, which may have been set
// only after the connection was made.
void watchCertificate(){
  Link& link = tlsLink;
  if (!link.on || !ownCertificates || millis() - lastCertificateCheckAt < kCertificateCheckMs)
  {
    return;
  }
  lastCertificateCheckAt = millis();
  char problem[sizeof(link.problem)];
  if (certificateProblem(problem, sizeof(problem)))
  {
    if (link.mqtt.connected())
    {
      trc(F("The certificate in the settings isn't valid: closing the encrypted connection"));
      // Not a tidy MQTT goodbye: the broker then publishes the last will, so the broker's side sees it too
      link.transport->stop();
      strlcpy(link.problem, problem, sizeof(link.problem));
    }
    return;
  }
  // Valid, but not for long any more: say so on the status topic, once a day
  mqttcore::Moment now;
  mqttcore::Moment until;
  bool warningDue = !expiryWarned || millis() - lastExpiryWarningAt >= kExpiryWarningMs;
  if (warningDue && certificatesReadable && clockNow(&now) && mqttConnected() &&
      mqttcore::validityAt(certificatePeriods, certificateCount, now, &until) == mqttcore::Validity::Valid)
  {
    long days = mqttcore::daysUntil(until, now);
    if (days <= MqttCertificateWarnDays)
    {
      char status[80];
      snprintf(status, sizeof(status), "{\"status\":\"MQTT certificate expires soon\",\"days_left\":%ld}", days);
      mqttPublish(root_topicStatus, status, false);
      expiryWarned = true;
      lastExpiryWarningAt = millis();
    }
  }
}

}  // namespace

void SetupMqttTopics()
{
  sprintf(root_topicStatus, "%s/%s", Hostname, def_topicStatus);
  sprintf(root_topicIn, "%s/%s", Hostname, def_topicIn);
  sprintf(root_topicArmHomekit, "%s/%s", Hostname, def_topicArmHomekit);
  sprintf(root_topicHassio, "%s/%s", Hostname, def_topicHassio);
  sprintf(root_topicOut, "%s/%s", Hostname, def_topicOut);
  sprintf(root_topicHassioArm, "%s/%s", Hostname, def_topicHassioArm);
  sprintf(root_topicArmUser, "%s/%s", Hostname, def_topicArmUser);
  sprintf(LWT, "%s/LWT", Hostname);
}

void mqttBegin(MqttMessageHandler onMessage){
  messageHandler = onMessage;
  String mac = WiFi.macAddress();
  bothOn = portal::checkboxOn(mqttPlainSettings.enabled) && portal::checkboxOn(mqttTlsSettings.enabled);
  if (bothOn)
  {
    // A key for this run of the bridge only (the radio is on: these are real random numbers)
    duplicates.setKey((uint64_t)esp_random() << 32 | esp_random());
  }
  for (size_t i = 0; i < kLinkCount; i++)
  {
    Link& link = *links[i];
    link.on = portal::checkboxOn(link.settings.enabled);
    snprintf(link.clientId, sizeof(link.clientId), "%s%s", mac.c_str(), link.idSuffix);
    if (!link.on)
    {
      continue;
    }
    if (link.secure)
    {
      secureTransport = new NetworkClientSecure();
      secureTransport->setConnectionTimeout(MqttConnectTimeoutMs);
      secureTransport->setHandshakeTimeout(MqttTlsHandshakeTimeoutSeconds);
      ownCertificates = mqttTlsCertificates[0] != 0;
      if (ownCertificates)
      {
        certificatesReadable = readCertificates(mqttTlsCertificates, certificatePeriods, kMaxBrokerCertificates,
                                                &certificateCount) &&
                               certificateCount <= kMaxBrokerCertificates;
      }
      else
      {
        secureTransport->useBuiltinCACertBundle();
      }
      link.transport = secureTransport;
    }
    else
    {
      link.transport = &plainTransport;
    }
    link.mqtt.setClient(*link.transport);
    link.mqtt.setBufferSize(MqttBufferSize);
    link.mqtt.setSocketTimeout(MqttReplyTimeoutSeconds);
    link.mqtt.setKeepAlive(bothOn ? MqttKeepAliveBothSeconds : MqttKeepAliveSeconds);
    link.mqtt.setCallback([i](char* topic, uint8_t* payload, unsigned int length) {
      onLinkMessage(i, topic, payload, length);
    });
  }
}

void mqttConnectNow(){
  if (WiFi.status() != WL_CONNECTED)
  {
    return;
  }
  for (Link* link : links)
  {
    if (link->on && !link->mqtt.connected())
    {
      tryConnect(*link);
    }
  }
}

void handleMqttKeepAlive(){
  pump();
  watchCertificate();
  duplicates.forgetOld(millis());

  Link* down = NULL;
  for (Link* link : links)
  {
    if (link->on && !link->mqtt.connected() && retryDue(*link) && down == NULL)
    {
      down = link;
    }
  }
  if (down == NULL)
  {
    return;
  }
  if (WiFi.status() != WL_CONNECTED)
  {
    // The Wi-Fi library rejoins by itself, except after some failures: start it again now and then
    static unsigned long lastWifiBegin = 0;
    if (millis() - lastWifiBegin > WifiRejoinMs)
    {
      lastWifiBegin = millis();
      WiFi.begin();
    }
    return;
  }
  // One try per call: the main loop (the panel's serial port, the portal, OTA) gets its turn before the next
  tryConnect(*down);
}

bool mqttConnected(){
  for (Link* link : links)
  {
    if (reaches(*link))
    {
      return true;
    }
  }
  return false;
}

bool mqttPublish(const char* topic, const char* payload, bool retain){
  bool published = false;
  bool failed = false;
  for (Link* link : links)
  {
    if (!reaches(*link))
    {
      continue;
    }
    if (link->mqtt.publish(topic, payload, retain))
    {
      published = true;
    }
    else
    {
      failed = true;
    }
  }
  return published && !failed;
}

bool mqttSubscribe(const char* topic){
  bool subscribed = false;
  bool failed = false;
  for (Link* link : links)
  {
    if (!reaches(*link))
    {
      continue;
    }
    if (link->mqtt.subscribe(topic))
    {
      subscribed = true;
    }
    else
    {
      failed = true;
    }
  }
  return subscribed && !failed;
}

void hassZoneTopic(char* out, size_t outSize, int partition, int zone, const char* suffix){
  if (usePartitions)
  {
    snprintf(out, outSize, "%s/%d/zone%d%s", root_topicHassio, partition, zone, suffix);
  }
  else
  {
    snprintf(out, outSize, "%s/zone%d%s", root_topicHassio, zone, suffix);
  }
}

void sendMQTT(String topicNameSend, String dataStr, bool retain){
  pump();
  boolean pubresult = mqttPublish(topicNameSend.c_str(), dataStr.c_str(), retain);
  if (TRACE)
  {
    Debug.print("Sent:");
    Debug.print("\"" + dataStr + "\"");
    Debug.print(" to Topic:");
    Debug.println(topicNameSend);
    Debug.print("with pubresult :");
    Debug.println(pubresult);
  }
}

void sendCharMQTT(char* topic, char* data, bool retain){
  pump();
  if (TRACE)
  {
    Debug.print("Sending MQmessage to topic: ");
    Debug.println(topic);
    Debug.print("With data: ");
    Debug.println(data);
  }
  mqttPublish(topic, data, retain);
}

size_t mqttBrokerCount(){
  return kLinkCount;
}

MqttBrokerStatus mqttBrokerStatus(size_t index){
  Link& link = *links[index];
  MqttBrokerStatus status = {
    link.title, link.on, link.settings.server, link.settings.port, link.on && link.mqtt.connected(),
    link.problem, NULL, false,
  };
  if (!link.secure || !link.on)
  {
    return status;
  }

  // What the broker's certificate is checked against
  status.certificate = link.certificateText;
  size_t size = sizeof(link.certificateText);
  if (!ownCertificates)
  {
    strlcpy(link.certificateText, "Checked against the public certificate authorities", size);
    return status;
  }
  if (!certificatesReadable)
  {
    strlcpy(link.certificateText, "The one in the settings can't be read", size);
    return status;
  }
  mqttcore::Moment now;
  mqttcore::Moment when;
  char date[11];
  if (!clockNow(&now))
  {
    // No clock yet: the dates as they are, unchecked
    mqttcore::formatDate(mqttcore::latestEnd(certificatePeriods, certificateCount), date, sizeof(date));
    snprintf(link.certificateText, size, "From the settings, valid until %s", date);
    return status;
  }
  mqttcore::Validity validity = mqttcore::validityAt(certificatePeriods, certificateCount, now, &when);
  mqttcore::formatDate(when, date, sizeof(date));
  switch (validity)
  {
    case mqttcore::Validity::NotYetValid:
      snprintf(link.certificateText, size, "From the settings, valid only from %s", date);
      break;
    case mqttcore::Validity::Expired:
      snprintf(link.certificateText, size, "From the settings, expired on %s", date);
      break;
    case mqttcore::Validity::Valid:
    {
      long days = mqttcore::daysUntil(when, now);
      if (days <= MqttCertificateWarnDays)
      {
        char left[24];
        mqttcore::formatTimeLeft(days, left, sizeof(left));
        snprintf(link.certificateText, size, "From the settings, valid until %s (%s)", date, left);
        status.certificateWarning = true;
      }
      else
      {
        snprintf(link.certificateText, size, "From the settings, valid until %s", date);
      }
      break;
    }
  }
  return status;
}
