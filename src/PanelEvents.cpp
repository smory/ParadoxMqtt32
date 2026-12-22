#include "PanelEvents.h"

#include <ParadoxEvents.h>

#include <HassDiscovery.h>

#include "ArmState.h"
#include "Log.h"
#include "Mqtt.h"
#include "PanelCommands.h"
#include "PanelLink.h"
#include "Zones.h"
#include "ZoneConfig.h"

static void sendACFail(bool acfailure)
{
  JsonDocument json;
  char doc[64];
  json["ACfailure"] = acfailure;
  char topic[128];
  sprintf(topic, "%s/%s", root_topicStatus, "ACFailure");
  serializeJson(json, doc);
  sendCharMQTT(topic, doc, false);
}

// Hash of the attributes last published per zone (0 = none yet since boot), so they go out once per boot and
// again only when the label, the zone type or which attributes are published changes.
static uint32_t publishedAttributesHash[paradox::kZoneCount + 1];

static uint8_t selectionMask(const hass::ZoneAttributeSelection& s){
  return (s.label ? 1 : 0) | (s.zoneType ? 2 : 0) | (s.zoneTypeFriendly ? 4 : 0);
}

static uint32_t attributesHash(const String& label, int zoneType, uint8_t selMask){
  uint32_t hash = 2166136261u;  // FNV-1a over the label, the zone type and the attribute selection
  for (unsigned int i = 0; i < label.length(); i++)
  {
    hash ^= (uint8_t)label[i];
    hash *= 16777619u;
  }
  hash ^= (uint32_t)(zoneType + 1);  // 0 while the type isn't known
  hash *= 16777619u;
  hash ^= selMask;
  hash *= 16777619u;
  return hash == 0 ? 1 : hash;
}

// Publish a zone's label, and its type once the zone definitions are known, as its Home Assistant attributes,
// retained (hass::zoneAttributes()). The label comes only with events, so this is the one place that publishes them.
static void sendZoneAttributes(byte zone, byte partition, String label){
  label.trim();
  if (zone < 1 || zone > paradox::kZoneCount || label.length() == 0)
  {
    return;
  }
  int zoneType = zoneDefinitionsKnown() ? zoneDefinitions[zone - 1].type : -1;
  hass::ZoneAttributeSelection select = zoneAttributeSelection();
  uint32_t hash = attributesHash(label, zoneType, selectionMask(select));
  if (publishedAttributesHash[zone] == hash)
  {
    return;
  }
  char output[192];
  if (hass::zoneAttributes(output, sizeof(output), label.c_str(), zoneType,
                           zoneType >= 0 ? paradox::zoneTypeName(zoneType) : NULL, select) == 0)
  {
    return;
  }
  char topic[96];
  hassZoneTopic(topic, sizeof(topic), partition, zone, "/attributes");
  sendCharMQTT(topic, output, true);
  publishedAttributesHash[zone] = hash;
}

void republishZoneAttributes(){
  // Clear the per-zone cache first so nothing is held back as unchanged, then send each known zone again.
  for (int zone = 1; zone <= paradox::kZoneCount; zone++)
  {
    publishedAttributesHash[zone] = 0;
  }
  for (int zone = 1; zone <= paradox::kZoneCount; zone++)
  {
    const char* label = zoneLabel(zone);
    if (!zoneBroadcastEnabled(zone) || label[0] == 0)
    {
      continue;  // off zones are cleared by publishDiscovery(); zones not seen yet wait for their next event
    }
    // The attributes topic's partition, as publishDiscovery() builds it (the stored partition is 1-based)
    int partition = (zoneDefinitionsKnown() && zoneDefinitions[zone - 1].partition > 0)
                        ? zoneDefinitions[zone - 1].partition - 1
                        : 0;
    sendZoneAttributes(zone, partition, String(label));
  }
}

// Who armed or disarmed: events 29 and 31-33 carry the user number (sub-event) and the user's label;
// special arming and disarming (30, 34) carry how it happened (auto-arming, keyswitch, software ...).
static void sendArmUser(byte event, byte sub_event, byte partition, const String& label, const char* dtOFEvent){
  const char* action = NULL;
  const char* textPrefix = NULL;
  bool withUser = true;
  switch (event)
  {
    case 29: action = "armed"; textPrefix = "Armed by "; break;
    case 31: action = "disarmed"; textPrefix = "Disarmed by "; break;
    case 32: action = "disarmed after alarm"; textPrefix = "Disarmed after alarm by "; break;
    case 33: action = "alarm cancelled"; textPrefix = "Alarm cancelled by "; break;
    case 30: action = "armed"; textPrefix = "Armed: "; withUser = false; break;
    case 34: action = "disarmed"; textPrefix = "Disarmed: "; withUser = false; break;
    default: return;
  }

  JsonDocument json;
  String who;
  if (withUser)
  {
    who = label.length() > 0 ? label : "user " + String(sub_event);
    json["user"] = sub_event;
    json["label"] = label;
  }
  else
  {
    who = getSubEvent(event, sub_event);
    if (who.length() == 0)
    {
      who = getEvent(event);
    }
  }
  json["text"] = String(textPrefix) + who;
  json["action"] = action;
  json["partition"] = partition;
  json["time"] = dtOFEvent;
  char output[384];
  serializeJson(json, output);
  sendCharMQTT(root_topicArmUser, output, false);
}

static void processMessage(byte event, byte sub_event, byte partition, String dummy, char* dtOFEvent){
  char ZoneTopic[128];
  if ((event == 44 || event == 45) && sub_event == 1)
  {
    bool acfail = event == 44 ? true : false;
    sendACFail(acfail);
  }

  // The arm state is kept for partitions 0 and 1 only; ignore it for any other partition byte.
  bool armStateEvent = (Hassio || HomeKit) && partition < 2;

  if (armStateEvent && (event == 2 || event == 6))
  {
    updateArmStatus(event, sub_event, partition);
  }

  // Don't send the arm event now, send it on the next message, because it might be updated to sleep or stay.
  if (armStateEvent && (event != 2 and sub_event != 12))
  {
    if (homekitStatus[partition].sent != homekitStatus[partition].intArmStatus)
    {
      sendArmStatus();
      homekitStatus[partition].sent = homekitStatus[partition].intArmStatus;
    }
  }

  if (armStateEvent && (event == 29))
  {
    sendArmStatus();
    homekitStatus[partition].sent = homekitStatus[partition].intArmStatus;
  }

  // A zone open/close event (sub_event is the zone number). Learn the label even for a zone that isn't
  // broadcast: the portal shows it, and it is ready should the zone be switched back on.
  if (event == 1 || event == 0)
  {
    String zoneLabelText = dummy;
    zoneLabelText.trim();
    noteZoneLabel(sub_event, zoneLabelText.c_str());
  }

  if ((Hassio) && (event == 1 || event == 0) && zoneBroadcastEnabled(sub_event))
  {
    hassZoneTopic(ZoneTopic, sizeof(ZoneTopic), partition, sub_event, "");
    String zonestatus = event == 1 ? "ON" : "OFF";
    sendMQTT(ZoneTopic, zonestatus, true);
    sendZoneAttributes(sub_event, partition, dummy);
  }

  if ((HomeKit) && (event == 1 || event == 0) && zoneBroadcastEnabled(sub_event))
  {
    char output[192];
    JsonDocument homekitmsg;
    homekitmsg["zone"] = sub_event;
    dummy.trim();
    homekitmsg["zoneName"] = String(dummy);
    homekitmsg["partition"] = partition;
    homekitmsg["state"] = event == 1 ? true : false;
    serializeJson(homekitmsg, output);
    sprintf(ZoneTopic, "%s/zone%d", root_topicArmHomekit, sub_event);
    sendCharMQTT(ZoneTopic, output, false);
  }

  if (Hassio)
  {
    sendArmUser(event, sub_event, partition, dummy, dtOFEvent);
  }

  if (SendAllE0events)
  {
    char outputMQ[320];
    JsonDocument root;
    root["DTofEvent"] = dtOFEvent;
    root["event"] = event;
    root["sub_event"] = sub_event;
    root["partition"] = partition;
    if (SendEventDescriptions)
    {
      root["sub_eventD"] = getSubEvent(event, sub_event);
      root["eventD"] = getEvent(event);
    }
    root["data"] = dummy;
    serializeJson(root, outputMQ);
    sendCharMQTT(root_topicOut, outputMQ, false);
  }
}

// Convert a fixed-length panel label to a trimmed UTF-8 String (see ParadoxText.h).
static String paradoxLabelToUtf8(const char* label, int length){
  char text[paradox::kLabelUtf8Size];
  paradox::labelToUtf8((const uint8_t*)label, length, text, sizeof(text));
  return String(text);
}

void answer_E0(){
  String zlabel = "";

  if (inData[14] != 1)
  {
    zlabel = paradoxLabelToUtf8(&inData[15], 16);
  }
  // Room for any byte values (the date fields are 0-99), so a damaged frame can't overflow it
  char dateOfEvent[32];
  snprintf(dateOfEvent, sizeof(dateOfEvent), "%02d/%02d/%02d %02d:%02d", inData[2], inData[3], inData[4], inData[5],
           inData[6]);

  processMessage(inData[7], inData[8], inData[9], zlabel, dateOfEvent);
  if (inData[7] == 48 && inData[8] == 3)
  {
    panelSessionClosed();
    trc(F("Recieved PanelConnected = false"));
  }
  else if (inData[7] == 48 && inData[8] == 2)
  {
    panelLogOnEventReceived();
    trc(F("Recieved PanelConnected = true"));
  }
}

void readSerial(){
  if (!readFrame())
  {
    return;
  }
  trc("Reading main loop");
  publishRawInData("loop");

  if ((inData[0] & 0xF0) == 0xE0)
  {
    trc(F("start  answer_E0"));
    answer_E0();
  }

  traceInData();
}
