#include "PanelEvents.h"

#include <ParadoxEvents.h>

#include <ParadoxZones.h>

#include "ArmState.h"
#include "Log.h"
#include "Mqtt.h"
#include "PanelCommands.h"
#include "PanelLink.h"
#include "ZoneConfig.h"
#include "ZoneState.h"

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

  // A zone closed (0) or opened (1): the sub-event is the zone's number
  bool zoneEvent = event == 0 || event == 1;
  if (zoneEvent)
  {
    handleZoneEvent(sub_event, partition, event == 1, dummy);
  }

  if (Hassio)
  {
    sendArmUser(event, sub_event, partition, dummy, dtOFEvent);
  }

  // A zone that is switched off isn't broadcast here either. Only its opening and closing: what else the panel
  // reports of it (an alarm, a tamper, a bypass) is still sent.
  if (SendAllE0events && !(zoneEvent && !zoneBroadcastEnabled(sub_event)))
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
    // The event's label. A zone's label only while the zone settings publish the labels; the field stays, empty
    // as it is for an event without a label. Other labels (the user who armed, a module) aren't the zones'.
    if (paradox::eventHasZoneLabel(event) && !zoneLabelsPublished())
    {
      root["data"] = "";
    }
    else
    {
      root["data"] = dummy;
    }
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
  // The event's own bytes first: handling it publishes, and nothing that happens meanwhile may change which
  // event this is
  byte event = inData[7];
  byte subEvent = inData[8];
  byte partition = inData[9];
  String zlabel = "";

  if (inData[14] != 1)
  {
    zlabel = paradoxLabelToUtf8(&inData[15], 16);
  }
  // Room for any byte values (the date fields are 0-99), so a damaged frame can't overflow it
  char dateOfEvent[32];
  snprintf(dateOfEvent, sizeof(dateOfEvent), "%02d/%02d/%02d %02d:%02d", inData[2], inData[3], inData[4], inData[5],
           inData[6]);

  processMessage(event, subEvent, partition, zlabel, dateOfEvent);
  if (event == 48 && subEvent == 3)
  {
    panelSessionClosed();
    trc(F("Recieved PanelConnected = false"));
  }
  else if (event == 48 && subEvent == 2)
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
