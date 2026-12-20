#include "PanelCommands.h"

#include <time.h>

#include "ArmState.h"
#include "Log.h"
#include "Mqtt.h"
#include "PanelEvents.h"
#include "PanelInfo.h"
#include "PanelLink.h"

bool PanelConnected = false;

// The code that opened the session, as a salted fingerprint: the code itself isn't kept.
static bool sessionCodeKnown = false;
static uint32_t sessionCodeSalt = 0;
static uint32_t sessionCodeFingerprint = 0;

static void rememberSessionCode(const paradox::UserCode& code){
  sessionCodeSalt = esp_random();
  sessionCodeFingerprint = paradox::codeFingerprint(code, sessionCodeSalt);
  sessionCodeKnown = true;
}

bool sessionOpenWithCode(const paradox::UserCode& code){
  return PanelConnected && sessionCodeKnown &&
         paradox::codeFingerprint(code, sessionCodeSalt) == sessionCodeFingerprint;
}

static bool logOnEventReceived = false;

void panelLogOnEventReceived(){
  PanelConnected = true;
  logOnEventReceived = true;
}

// After a successful login: wait for the panel's log-on event, handling events meanwhile.
static void waitForLogOnEvent(){
  unsigned long start = millis();
  while (!logOnEventReceived && millis() - start < PanelLogOnEventTimeoutMs)
  {
    if (readFrame())
    {
      publishRawInData("logon-wait");
      if ((inData[0] & 0xF0) == 0xE0)
      {
        answer_E0();
      }
    }
    yield();
  }
#if PANEL_DEBUG
  char label[48];
  snprintf(label, sizeof(label), logOnEventReceived ? "logon-event(%lu ms)" : "logon-event-timeout(%lu ms)",
           millis() - start);
  publishRawBytes(label, NULL, 0);
#endif
}

void panelSessionClosed(){
  PanelConnected = false;
  sessionCodeKnown = false;
  sessionCodeFingerprint = 0;
}

void forgetPanelSession(){
  trc(F("Forgetting the panel session"));
  panelSessionClosed();
}

PanelReply doLogin(const paradox::UserCode& code){
  byte data[MessageLength];
  byte data1[MessageLength];

  trc(F("Running doLogin Function"));
  sessionCodeKnown = false;
  logOnEventReceived = false;
  paradox::buildStartCommunication(data);

  // The start frame carries no code: when the panel doesn't answer it, it is sent once more.
  PanelReply startReply = ReplyTimeout;
  for (int attempt = 1; attempt <= 2 && startReply == ReplyTimeout; attempt++)
  {
    if (attempt > 1)
    {
      trc(F("No reply to 0x5f command, trying once more"));
      publishRawBytes("retry login", NULL, 0);
    }
    trc(F("sending command 0x5f to panel"));
    writePanelFrame(data);
    startReply = readSerialQuick(0x00, PanelReplyTimeoutMs);
  }
  if (startReply != ReplyOk)
  {
    trc(F("No reply to 0x5f command"));
    // A log-on event handled while waiting (another module logging in) may have set PanelConnected
    panelSessionClosed();
    return startReply;
  }

  trc(F("got callback from 0x5f command"));
  rememberPanelInfo((const uint8_t*)inData);
  paradox::buildLogin(data1, (const uint8_t*)inData, code, USE6DigitCode);
  // Never trace this frame: bytes 14-16 carry the user code. Sent once only, also when no reply comes: the panel
  // may have rejected the code and its reply got lost, and every wrong code counts toward a keypad lockout.
  trc("sending command 0x00 to panel");

  writePanelFrame(data1);
  paradox::wipeMemory(data1, sizeof(data1));  // the serial driver has its own copy

  PanelReply loginReply = readSerialQuick(0x10, PanelReplyTimeoutMs);
  if (loginReply == ReplyOk)
  {
    PanelConnected = true;
    rememberSessionCode(code);
    trc(F("Panel login success"));
    waitForLogOnEvent();
  }
  else
  {
    // The panel may keep a session an earlier code opened, and a log-on event handled while waiting
    // may have set PanelConnected: neither may let a command with this code through.
    panelSessionClosed();
    trc(F("Panel login failed"));
  }

  trc(F("Panel login complete"));
  return loginReply;
}

PanelReply readMemory(uint16_t address){
  byte data[MessageLength];
  paradox::buildMemoryRead(data, address);

  PanelReply reply = ReplyTimeout;
  for (int attempt = 1; attempt <= 2; attempt++)
  {
    if (attempt > 1)
    {
      trc(F("No reply to memory read, trying once more"));
#if PANEL_DEBUG
      char label[32];
      snprintf(label, sizeof(label), "retry read %04X", address);
      publishRawBytes(label, NULL, 0);
#endif
    }
    writePanelFrame(data);
    reply = readSerialQuick(0x50, PanelReplyTimeoutMs, address & 0xFF, address >> 8);
    if (reply != ReplyTimeout)
    {
      break;
    }
  }
  return reply;
}

// Status block 0 or 1 (RAM address 0x80): ReplyOk when the reply is in inData.
static PanelReply requestStatusBlock(byte block){
  return readMemory(paradox::kRamStatusBase + block);
}

void PanelStatus0(){
  trc(F("sending Panel Status 0 command to panel"));
  if (requestStatusBlock(0) != ReplyOk)
  {
    trc(F("No reply to Panel Status 0"));
    sendMQTT(root_topicStatus, "{\"status\":\"No reply to panel status 0\"}", false);
    return;
  }
  paradox::SystemStatus status;
  paradox::parseStatusBlock0((const uint8_t*)inData, status);

  JsonDocument root;
  root["Timer_Loss"] = String(status.timerLoss);
  root["PowerTrouble"] = String(status.powerTrouble);
  root["ACFailureTrouble"] = String(status.acFailure);
  root["TelephoneLineTrouble"] = String(status.telephoneLine);
  // Raw levels, kept for existing users: PSUDCVoltage is the DC (AUX) output, BatteryDCVoltage the battery.
  root["PSUDCVoltage"] = String(status.dcLevel);
  root["BatteryDCVoltage"] = String(status.batteryLevel);
  root["BatteryTrouble"] = String(status.batteryTrouble);
  root["ACInputDCVoltageLevel"] = String(status.inputLevel);
  // The same in volts, as numbers with one decimal
  root["InputVoltage"] = serialized(String(paradox::inputVoltageTenths(status.inputLevel) / 10.0, 1));
  root["BatteryVoltage"] = serialized(String(paradox::dcVoltageTenths(status.batteryLevel) / 10.0, 1));
  root["DCVoltage"] = serialized(String(paradox::dcVoltageTenths(status.dcLevel) / 10.0, 1));
  char output[384];
  serializeJson(root, output);
  char topic[128];
  sprintf(topic, "%s/PanelStatus0", root_topicStatus);
  sendCharMQTT(topic, output, false);

  // Zones in four messages of 8: {"Z1":0,...,"Z8":0}
  sprintf(topic, "%s/ZoneStatus", root_topicStatus);
  for (int first = 0; first < paradox::kZoneCount; first += 8)
  {
    JsonDocument zoneJson;
    for (int zone = first; zone < first + 8; zone++)
    {
      zoneJson["Z" + String(zone + 1)] = status.zoneOpen[zone] ? 1 : 0;
    }
    serializeJson(zoneJson, output);
    sendCharMQTT(topic, output, false);
  }
}

// Publish status/N/PanelStatus1 for one partition.
static void publishPartitionStatus(int partition, const paradox::PartitionStatus& p)
{
  JsonDocument panelstatus1;
  char panelst[256];
  panelstatus1["Partition"] = partition;
  panelstatus1["Fire"] = p.fire;
  panelstatus1["Audible"] = p.audible;
  panelstatus1["Silent"] = p.silent;
  panelstatus1["AlarmFlg"] = p.alarm;
  panelstatus1["StayFlg"] = p.stay;
  panelstatus1["SleepFlg"] = p.sleep;
  panelstatus1["ArmFlg"] = p.arm;
  panelstatus1["zoneisbypassed"] = p.zoneBypassed;
  serializeJson(panelstatus1, panelst);
  char topic[128];
  sprintf(topic, "%s/%d/PanelStatus1", root_topicStatus, partition);
  sendCharMQTT(topic, panelst, false);
}

void PanelStatus1(){
  trc(F("sending Panel Status 1 command to panel"));
  if (requestStatusBlock(1) != ReplyOk)
  {
    trc(F("No reply to Panel Status 1"));
    sendMQTT(root_topicStatus, "{\"status\":\"No reply to panel status 1\"}", false);
    return;
  }

  paradox::PartitionStatus partitions[2];
  paradox::parseStatusBlock1((const uint8_t*)inData, partitions);
  for (int partition = 0; partition < 2; partition++)
  {
    publishPartitionStatus(partition, partitions[partition]);
    setArmStatusFromPanel(partition, partitions[partition]);
  }

  sendArmStatus();
}

void panelSetDate(){
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo))
  {
    Debug.println("Failed to obtain time");
    trc(F("ERROR getting NTP Date "));
    sendMQTT(root_topicStatus, "{\"status\":\"ERROR getting NTP Date  \" }", false);
    return;
  }

  Debug.println(&timeinfo, "%A, %B %d %Y %H:%M:%S");

  byte data[MessageLength];
  paradox::buildSetDate(data, timeinfo.tm_year + 1900, timeinfo.tm_mon + 1, timeinfo.tm_mday,
                        timeinfo.tm_hour, timeinfo.tm_min);
  trc("sending setDate command to panel");
  writePanelFrame(data);
  PanelReply reply = readSerialQuick(0x30, PanelControlReplyTimeoutMs);
  if (reply == ReplyOk)
  {
    char status[80];
    snprintf(status, sizeof(status), "{\"status\":\"Panel clock set\",\"time\":\"%04d-%02d-%02d %02d:%02d\"}",
             timeinfo.tm_year + 1900, timeinfo.tm_mon + 1, timeinfo.tm_mday, timeinfo.tm_hour, timeinfo.tm_min);
    sendMQTT(root_topicStatus, status, false);
  }
  else if (reply == ReplyTimeout)
  {
    sendMQTT(root_topicStatus, "{\"status\":\"No reply to setdate\"}", false);
  }
  else if (reply == ReplyError)
  {
    sendMQTT(root_topicStatus, "{\"status\":\"Panel rejected setdate\",\"code\":" + String((byte)inData[2]) + "}", false);
  }

  if (TRACE)
  {
    Debug.println(timeinfo.tm_hour);
    Debug.println(timeinfo.tm_min);
    Debug.println(timeinfo.tm_year);
    Debug.println(timeinfo.tm_yday);
    Debug.println(timeinfo.tm_wday);
    Debug.println(timeinfo.tm_mon);
    Debug.println(timeinfo.tm_mday);
    Debug.println("***************");
    for (int i = 0; i < MessageLength; i++)
    {
      Debug.print("Address-");
      Debug.print(i);
      Debug.print("=");
      Debug.println(data[i], HEX);
    }
  }
}

void ControlPanel(const paradox::Command& data){
  byte armdata[MessageLength];
  paradox::buildControl(armdata, data.command, data.subcommand);

  trc(F("sending Arm command to panel"));
  writePanelFrame(armdata);

  // Wait for the panel's answer and report a problem, but never send again by itself:
  // bypass toggles, so a repeat could undo a bypass the panel already did.
  PanelReply reply = readSerialQuick(0x40, PanelControlReplyTimeoutMs);
  if (reply == ReplyTimeout)
  {
    trc(F("No reply to command"));
    sendMQTT(root_topicStatus, "{\"status\":\"No reply to command\"}", false);
  }
  else if (reply == ReplyError)
  {
    trc(F("Panel rejected command"));
    sendMQTT(root_topicStatus, "{\"status\":\"Panel rejected command\",\"code\":" + String((byte)inData[2]) + "}", false);
  }
}
