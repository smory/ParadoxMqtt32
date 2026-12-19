#include "Mqtt.h"

#include <WiFi.h>

#include "Log.h"

WiFiClient espClient;
PubSubClient client(espClient);

char root_topicStatus[50];
char root_topicOut[50];
char root_topicIn[50];
char root_topicHassioArm[50];
char root_topicHassio[50];
char root_topicArmHomekit[50];
char root_topicArmUser[50];
char LWT[50];

char Mqtt_ServerAddress[50];
char Mqtt_ServerPort[50];
char Mqtt_Username[50];
char Mqtt_Password[50];

long lastReconnectAttempt = 0;
void (*onMqttConnected)() = NULL;

void SetupMqttServer()
{
  strcpy(Mqtt_ServerAddress, mqtt_server);
  strcpy(Mqtt_ServerPort, mqtt_port);
  strcpy(Mqtt_Username, mqtt_user);
  strcpy(Mqtt_Password, mqtt_password);
}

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

void handleMqttKeepAlive(){
  if (!client.connected()) {
    long now = millis();
    if (now - lastReconnectAttempt > 5000) {
      lastReconnectAttempt = now;
      if (reconnect()) {
        lastReconnectAttempt = 0;
      }
    }
  } else {
    client.loop();
  }
}

void subscribing(char* topicName){
  boolean pubresult = client.subscribe(topicName);
  if (pubresult) {
    trc("subscription OK to");
    trc(String(topicName));
  }
}

boolean reconnect() {
  // Loop until we're reconnected
  while (!client.connected()) {
    trc("Attempting MQTT connection...");
    String mqname = WiFi.macAddress();
    char charBuf[50];
    mqname.toCharArray(charBuf, 50);

    if (WiFi.status() != WL_CONNECTED) {
      WiFi.begin();
      vTaskDelay(5000);
    }

    if (client.connect(charBuf, Mqtt_Username, Mqtt_Password, LWT, 2, true, "OFF")) {
      trc("MQTT connected");
      sendMQTT(LWT, "ON", true);
      char topicNameRec[50];
      sprintf(topicNameRec, "%s/%s", Hostname, def_topicIn);
      subscribing(topicNameRec);
      if (onMqttConnected != NULL)
      {
        onMqttConnected();
      }
    } else {
      trc("failed, rc=");
      trc(String(client.state()));
      trc(" try again in 5 seconds");
      delay(5000);
    }
  }
  return client.connected();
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
  handleMqttKeepAlive();
  boolean pubresult = client.publish(topicNameSend.c_str(), dataStr.c_str(), retain);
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
  handleMqttKeepAlive();
  if (TRACE)
  {
    Debug.print("Sending MQmessage to topic: ");
    Debug.println(topic);
    Debug.print("With data: ");
    Debug.println(data);
  }
  client.publish(topic, data, retain);
}
