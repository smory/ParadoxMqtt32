// MQTT connection, topics and publishing.
#ifndef MQTT_H
#define MQTT_H

#include <PubSubClient.h>

#include "main.h"

extern PubSubClient client;

// <Hostname>/status, /out, /in, /hassio/Arm, /hassio, /HomeKit, /hassio/ArmUser and /LWT
extern char root_topicStatus[50];
extern char root_topicOut[50];
extern char root_topicIn[50];
extern char root_topicHassioArm[50];
extern char root_topicHassio[50];
extern char root_topicArmHomekit[50];
extern char root_topicArmUser[50];
extern char LWT[50];

// Broker settings: the defaults from main.h, then the values from /config.json or the setup portal
extern char Mqtt_ServerAddress[50];
extern char Mqtt_ServerPort[50];
extern char Mqtt_Username[50];
extern char Mqtt_Password[50];

extern long lastReconnectAttempt;

// Called after every (re)connect, once LWT ON is published and the in topic is subscribed. May be NULL.
extern void (*onMqttConnected)();

void SetupMqttServer();
void SetupMqttTopics();

// Connect (blocking until connected), publish LWT ON and subscribe to the in topic.
boolean reconnect();
// Call often: reconnects at most every 5 s when the connection is down, otherwise handles MQTT traffic.
void handleMqttKeepAlive();
void subscribing(char* topicName);

// Home Assistant zone topic: <Hostname>/hassio/zone<N><suffix>, or <Hostname>/hassio/<partition>/zone<N><suffix>
// with usePartitions. suffix is "" for the state and "/attributes" for the zone label.
void hassZoneTopic(char* out, size_t outSize, int partition, int zone, const char* suffix);

void sendMQTT(String topicNameSend, String dataStr, bool retain);
void sendCharMQTT(char* topic, char* data, bool retain);

#endif
