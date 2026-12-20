#include "CommandHandler.h"

#include <esp_wifi.h>
#include <sys/time.h>

#include "ArmState.h"
#include "Log.h"
#include "Mqtt.h"
#include "Discovery.h"
#include "PanelCommands.h"
#include "PanelInfo.h"
#include "PanelLink.h"
#include "Zones.h"

static bool RunningCommand = false;

// In-topic messages that arrived while a command ran: events published meanwhile call client.loop(),
// which delivers them. They carry the user code, so a slot is wiped once its message is taken.
struct QueuedMessage {
  char payload[InMessageMaxLength + 1];
  unsigned int length;
};
static QueuedMessage queuedMessages[InQueueLength];
static int queueHead = 0;
static int queueCount = 0;

// Messages dropped while a command ran, reported once it has run. Not when they arrive: publishing lets the MQTT
// client deliver the next message, which would be dropped and published in turn, a stack level deeper each time.
static unsigned int droppedTooLong = 0;
static unsigned int droppedQueueFull = 0;

// The message being handled, copied out of the MQTT client's buffer (a message that fills that buffer leaves no
// room for the terminating zero). Only one is handled at a time: RunningCommand queues the others.
static char currentMessage[InMessageMaxLength + 1];

// Zone definitions and discovery, after a command that ran in a session opened with its code
static bool followUpPending = false;
static bool zoneReadRequested = false;

// setdate waits for the next full minute, so the panel clock ends up exact to about a second (see
// paradox::setDateDelayMs). It waits here, before the login: other commands run meanwhile, and the panel can't end
// the session during the wait. Its code stays in RAM until then (at most a minute) and is wiped after it ran.
static bool setDatePending = false;
static paradox::Command pendingSetDate;
static unsigned long setDateQueuedAt = 0;
static uint32_t setDateDelay = 0;
static const time_t kClockSetAfter = 1700000000;  // earlier means NTP hasn't set the clock yet

// Runs inside the MQTT client's callback: must not publish (see droppedTooLong).
static void queueMessage(const byte* payload, unsigned int length){
  if (length > InMessageMaxLength)
  {
    trc(F("Command arrived while busy and is too long: dropped"));
    droppedTooLong++;
    return;
  }
  if (queueCount == InQueueLength)
  {
    trc(F("Command arrived while busy and the queue is full: dropped"));
    droppedQueueFull++;
    return;
  }
  QueuedMessage& slot = queuedMessages[(queueHead + queueCount) % InQueueLength];
  memcpy(slot.payload, payload, length);
  slot.length = length;
  queueCount++;
  trc(F("Command arrived while busy: queued"));
}

// Moves the oldest queued message to out (at least InMessageMaxLength + 1 bytes). False when none is queued.
static bool takeQueuedMessage(char* out, unsigned int& length){
  if (queueCount == 0)
  {
    return false;
  }
  QueuedMessage& slot = queuedMessages[queueHead];
  memcpy(out, slot.payload, slot.length);
  length = slot.length;
  paradox::wipeMemory(&slot, sizeof(slot));
  queueHead = (queueHead + 1) % InQueueLength;
  queueCount--;
  return true;
}

static bool hasDroppedMessages(){
  return droppedTooLong > 0 || droppedQueueFull > 0;
}

// Publishes the drops counted since the last report. Publishing may deliver more messages.
static void reportDroppedMessages(){
  if (droppedTooLong > 0)
  {
    unsigned int count = droppedTooLong;
    droppedTooLong = 0;
    sendMQTT(root_topicStatus, "{\"status\":\"Command too long, dropped\",\"count\":" + String(count) + "}", false);
  }
  if (droppedQueueFull > 0)
  {
    unsigned int count = droppedQueueFull;
    droppedQueueFull = 0;
    sendMQTT(root_topicStatus, "{\"status\":\"Bridge busy, command dropped\",\"count\":" + String(count) + "}", false);
  }
}

// "name=value" settings. Returns after handling one.
static void handleSetting(String progEvent){
  progEvent.toLowerCase();

  if (progEvent == "trace=1")
  {
    TRACE = 1;
    Debug.println("Trace is ON");
  }
  else if (progEvent == "trace=0")
  {
    TRACE = 0;
    Debug.println("Trace is OFF");
  }
  else if (progEvent == "ota=0")
  {
    OTAUpdate = 0;
    Debug.println("OTA update is OFF");
  }
  else if (progEvent == "ota=1")
  {
    OTAUpdate = 1;
    Debug.println("OTA update is ON");
  }
  else if (progEvent == "resetwifi=1")
  {
    Debug.println("Resetting WIFI Settings");
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT(); //load the flash-saved configs
    esp_wifi_init(&cfg); //initiate and allocate wifi resources (does not matter if connection fails)
    delay(2000); //wait a bit
    if (esp_wifi_restore() != ESP_OK)
    {
      Debug.println("WiFi is not initialized by esp_wifi_init ");
    }
    else
    {
      Debug.println("WiFi Configurations Cleared!");
    }
    delay(1000);
    ESP.restart();
  }
  else if (progEvent == "sendeventdescriptions=1")
  {
    SendEventDescriptions = 1;
    Debug.println("SendEventDescriptions is ON");
  }
  else if (progEvent == "sendeventdescriptions=0")
  {
    SendEventDescriptions = 0;
    Debug.println("SendEventDescriptions is OFF");
  }
#if PANEL_DEBUG
  else if (progEvent.startsWith("baud="))
  {
    // Change the panel serial speed at runtime (not saved across restarts)
    long baud = progEvent.substring(5).toInt();
    if (baud >= 1200 && baud <= 115200)
    {
      ParadoxSerial.updateBaudRate(baud);
      panelSessionClosed();
      serial_flush_buffer();
      sendMQTT(root_topicStatus, "{\"status\":\"Panel baud set to " + String(baud) + "\"}", false);
    }
    else
    {
      sendMQTT(root_topicStatus, "{\"status\":\"Invalid baud\"}", false);
    }
  }
#endif
  else
  {
    trc(F("error in ProgEvent payload "));
  }
}

// A JSON command: log in if needed, then run it.
static void runPanelCommand(const paradox::Command& data){
  // The panel checks the code only at login. For a command whose code didn't open the session (or a
  // session the bridge didn't open), log in again, so the panel checks the new code.
  if (PanelConnected && !sessionOpenWithCode(data.code))
  {
    trc(F("Code doesn't match the session, logging in again"));
    forgetPanelSession();
  }

  if (!PanelConnected)
  {
    trc(F("Panel not logged in"));
    // Never repeated, also not after a timeout: the panel may have rejected the code and its reply got lost (an
    // event colliding with it), and every wrong code counts toward a keypad lockout. doLogin() repeats only the
    // part without the code.
    doLogin(data.code);
    trc(PanelConnected ? "Panel logged in" : "Panel login failed");
  }

  // Only a session this command's code opened: PanelConnected alone can be set by another module's
  // log-on event while the login waits for its reply.
  bool sessionOpen = sessionOpenWithCode(data.code);
  followUpPending |= sessionOpen;

  if (!sessionOpen)
  {
    trc(F("Problem connecting to panel"));
    sendMQTT(root_topicStatus, "{\"status\":\"Problem connecting to panel\"}", false);
  }
  else if (data.command == paradox::kCmdPanelStatus)
  {
    trc(F("Running panel status command"));
    if (data.subcommand == 0)
    {
      PanelStatus0();
    }
    if (data.subcommand == 1)
    {
      PanelStatus1();
    }
  }
  else if (data.command == paradox::kCmdArmState)
  {
    trc(F("Running ArmState"));
    sendArmStatus();
  }
  else if (data.command == paradox::kCmdSetDate)
  {
    trc(F("Command Setdate"));
    panelSetDate();
  }
  else if (data.command == paradox::kCmdReadZones)
  {
    trc(F("Command readzones"));  // read in runFollowUp()
    zoneReadRequested = true;
  }
  else if (data.command != paradox::kCmdNone)
  {
    trc(F("Running Command"));
    // HomeKit target state, only for arm and disarm: for bypass and PGM the subcommand is a zone or
    // output number, not a partition.
    bool isArmCommand = data.command == paradox::kCmdStayArm || data.command == paradox::kCmdSleepArm ||
                        data.command == paradox::kCmdFullArm || data.command == paradox::kCmdDisarm;
    if (HomeKit && isArmCommand && data.subcommand < 2)
    {
      SecuritySystemCurrentStates ts = SecuritySystemCurrentStates::DISARMED;
      if (data.command == paradox::kCmdStayArm)
      {
        ts = SecuritySystemCurrentStates::STAY_ARM;
      }
      else if (data.command == paradox::kCmdSleepArm)
      {
        ts = SecuritySystemCurrentStates::NIGHT_ARM;
      }
      else if (data.command == paradox::kCmdFullArm)
      {
        ts = SecuritySystemCurrentStates::AWAY_ARM;
      }
      homekitStatus[data.subcommand].TargetState = ts;
      sendHomeBridgeState(data.subcommand, SecuritySystemStates::SecuritySystemTargetState, ts);
    }
    ControlPanel(data);
  }
  else
  {
    trc(F("Bad Command "));
    sendMQTT(root_topicStatus, "{\"status\":\"Bad Command\" }", false);
  }
}

// The zone definitions, once per boot or on readzones, and the panel model and firmware for Home Assistant
// when they changed. Runs after the queued commands, so it doesn't delay them.
static void runFollowUp(){
  if (!followUpPending)
  {
    return;
  }
  followUpPending = false;
  bool force = zoneReadRequested;
  zoneReadRequested = false;
  readZoneDefinitionsIfNeeded(force);
  if (takePanelInfoChanged())
  {
    publishDiscovery();
  }
}

static void scheduleSetDate(const paradox::Command& data){
  struct timeval now;
  gettimeofday(&now, NULL);
  // Without NTP time there is no minute to wait for: run it now, and it reports the missing time.
  uint32_t delayMs = now.tv_sec < kClockSetAfter ? 0 : paradox::setDateDelayMs(now.tv_sec, now.tv_usec / 1000);
  pendingSetDate = data;
  setDateQueuedAt = millis();
  setDateDelay = delayMs;
  setDatePending = true;
  if (delayMs > 0)
  {
    sendMQTT(root_topicStatus, "{\"status\":\"Setting the panel clock at the next full minute\",\"in_ms\":" + String(delayMs) + "}", false);
  }
}

// One in-topic message: a setting or a JSON command. payload has room for a terminating zero at [length].
static void handleMessage(char* payload, unsigned int length){
  payload[length] = '\0';

  // Never trace the payload, and don't copy a command (a String would leave it in freed heap): commands carry
  // the user code. Settings carry none.
  const char* equals = strchr(payload, '=');
  if (equals != NULL && equals != payload)
  {
    handleSetting(String(payload));
    return;
  }

  trc(F("parsing Recievied Json Data"));
  paradox::Command data;
  if (!paradox::parseCommandJson(payload, length, USE6DigitCode, data))
  {
    trc(F("Error parsing Json Command"));
    return;
  }
  trc(F("Json Data is ok "));
  if (!data.codeValid)
  {
    // Not even a login: a made-up code would count as a wrong one, toward a keypad lockout
    trc(F("Command without a valid code, not run"));
    sendMQTT(root_topicStatus, USE6DigitCode ? "{\"status\":\"Command not run: the code must have 6 digits\"}"
                                             : "{\"status\":\"Command not run: the code must have 4 digits\"}",
             false);
  }
  else if (data.command == paradox::kCmdSetDate)
  {
    scheduleSetDate(data);
  }
  else
  {
    runPanelCommand(data);
  }
  paradox::wipeMemory(&data, sizeof(data));
}

// The messages queued while a command ran, and the follow-up, until none are left. Reports the messages
// dropped meanwhile. RunningCommand is set.
static void runQueued(){
  unsigned int messageLength;
  do
  {
    reportDroppedMessages();  // may deliver more messages
    while (takeQueuedMessage(currentMessage, messageLength))
    {
      handleMessage(currentMessage, messageLength);
      paradox::wipeMemory(currentMessage, sizeof(currentMessage));
      reportDroppedMessages();
    }
    runFollowUp();  // may deliver more messages
  } while (queueCount > 0 || hasDroppedMessages());
}

void handleInMessage(byte* payload, unsigned int length) {
  if (RunningCommand)
  {
    queueMessage(payload, length);
    // The client keeps its buffer: the code would stay in it until a later message overwrites it
    paradox::wipeMemory(payload, length);
    return;
  }
  trc(F("Hey I got a callback "));
  RunningCommand = true;
  if (length > InMessageMaxLength)
  {
    trc(F("Command too long: dropped"));
    droppedTooLong++;  // reported by runQueued()
    paradox::wipeMemory(payload, length);
  }
  else
  {
    memcpy(currentMessage, payload, length);
    paradox::wipeMemory(payload, length);
    handleMessage(currentMessage, length);
    paradox::wipeMemory(currentMessage, sizeof(currentMessage));
  }
  runQueued();
  RunningCommand = false;
}

void runPendingCommands(){
  if (!setDatePending || RunningCommand || millis() - setDateQueuedAt < setDateDelay)
  {
    return;
  }
  RunningCommand = true;
  paradox::Command command = pendingSetDate;
  paradox::wipeMemory(&pendingSetDate, sizeof(pendingSetDate));
  setDatePending = false;
  runPanelCommand(command);
  paradox::wipeMemory(&command, sizeof(command));
  runQueued();
  RunningCommand = false;
}
