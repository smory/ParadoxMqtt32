#include "CommandHandler.h"

#include <sys/time.h>

#include "ArmState.h"
#include "BridgeUsers.h"
#include "Log.h"
#include "Mqtt.h"
#include "Discovery.h"
#include "PanelCommands.h"
#include "PanelInfo.h"
#include "PanelLink.h"
#include "Zones.h"

// In-topic messages wait here until the main loop runs them (runPendingCommands()). They arrive inside the MQTT
// client's callback, and that can be in the middle of anything that publishes, because publishing lets the
// clients handle their traffic first: an event of the panel being handled, or a command that is running. A
// command run right there would talk to the panel and handle newer events before the interrupted event is
// published, which would then leave its older state on the broker. The messages carry the user code, so a slot
// is wiped once its message is taken.
struct QueuedMessage {
  char payload[InMessageMaxLength + 1];
  unsigned int length;
};
static QueuedMessage queuedMessages[InQueueLength];
static int queueHead = 0;
static int queueCount = 0;

// Messages that were dropped, reported by the main loop. Not when they arrive: publishing lets the MQTT client
// deliver the next message, which would be dropped and published in turn, a stack level deeper each time.
static unsigned int droppedTooLong = 0;
static unsigned int droppedQueueFull = 0;

// The message being handled, taken out of the queue (it needs room for the terminating zero). Only one is
// handled at a time: the others wait in the queue.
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

// Runs inside the MQTT client's callback: must not publish (see droppedTooLong).
static void queueMessage(const byte* payload, unsigned int length){
  if (length > InMessageMaxLength)
  {
    trc(F("Command too long: dropped"));
    droppedTooLong++;
    return;
  }
  if (queueCount == InQueueLength)
  {
    trc(F("Command arrived while the queue is full: dropped"));
    droppedQueueFull++;
    return;
  }
  QueuedMessage& slot = queuedMessages[(queueHead + queueCount) % InQueueLength];
  memcpy(slot.payload, payload, length);
  slot.length = length;
  queueCount++;
  trc(F("Command queued"));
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
  else if (progEvent == "ota=1" || progEvent == "resetwifi=1")
  {
    // These two were settings once. They carry no code, so whoever can write the in topic could undo an OTA
    // block with the one, and with the other take the bridge off its network until someone sets it up on
    // site. Blocking updates (ota=0) stays: it opens nothing.
    trc(F("A setting that isn't taken over MQTT"));
    sendMQTT(root_topicStatus,
             progEvent == "ota=1"
                 ? "{\"status\":\"ota=1 isn't taken over MQTT: a restart of the bridge allows updates again\"}"
                 : "{\"status\":\"resetwifi=1 isn't taken over MQTT: change the network on the portal's Wi-Fi page\"}",
             false);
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
  uint32_t delayMs = now.tv_sec < ClockSetAfter ? 0 : paradox::setDateDelayMs(now.tv_sec, now.tv_usec / 1000);
  pendingSetDate = data;
  setDateQueuedAt = millis();
  setDateDelay = delayMs;
  setDatePending = true;
  if (delayMs > 0)
  {
    sendMQTT(root_topicStatus, "{\"status\":\"Setting the panel clock at the next full minute\",\"in_ms\":" + String(delayMs) + "}", false);
  }
}

static void reportNotRun(const char* why, const char* user){
  String status = String("{\"status\":\"Command not run: ") + why + "\"";
  if (user != NULL)
  {
    status += String(",\"user\":\"") + user + "\"";
  }
  sendMQTT(root_topicStatus, status + "}", false);
}

// A command of a bridge user: check its one-time code and whether the user may run it. True when it may run:
// data then has the user's panel code, which the bridge keeps. Otherwise nothing of it reaches the panel, and
// the status topic says why.
static bool authorizeUserCommand(paradox::Command& data){
  if (data.command == paradox::kCmdNone)
  {
    // Before the code is looked at: a command that is none doesn't use a code up
    trc(F("Bad Command "));
    sendMQTT(root_topicStatus, "{\"status\":\"Bad Command\" }", false);
    return false;
  }
  const char* problem = userCommandsProblem();
  if (problem != NULL)
  {
    trc(F("One-time codes can't be checked now"));
    reportNotRun(problem, NULL);
    return false;
  }

#if PANEL_DEBUG
  unsigned long checkStarted = micros();
#endif
  usercore::OtpAnswer answer = checkUserOtp(data.user, data.otp, data.command);
#if PANEL_DEBUG
  // How long the check held the bridge up: opening the user's record, the codes around now, and for a new
  // code the write to the flash
  char checkLabel[40];
  snprintf(checkLabel, sizeof(checkLabel), "otp-check(%lu us)", micros() - checkStarted);
#endif
  bool run = false;
  if (answer.result == usercore::OtpResult::Accepted && paradox::isValidUserCode(answer.code, USE6DigitCode))
  {
    data.code = paradox::parseUserCode(answer.code, USE6DigitCode);
    data.codeValid = true;
    run = true;
  }
  bool codeFits = run;
  usercore::OtpResult result = answer.result;
  uint32_t lockMinutes = (answer.lockSeconds + 59) / 60;
  // The name as the bridge keeps it (letters, digits, "-", "_", "."): never what the message said, which
  // could be anything. No name for a user that doesn't exist.
  char user[usercore::kNameMaxLength + 1] = "";
  if (answer.user >= 0)
  {
    strlcpy(user, bridgeUsers().at(answer.user).name, sizeof(user));
  }
  paradox::wipeMemory(&answer, sizeof(answer));  // before anything is published: it holds the panel code
#if PANEL_DEBUG
  publishRawBytes(checkLabel, NULL, 0);
#endif

  switch (result)
  {
    case usercore::OtpResult::Accepted:
      if (codeFits)
      {
        trc(F("One-time code accepted"));
        sendMQTT(root_topicStatus, String("{\"status\":\"Command accepted\",\"user\":\"") + user + "\"}", false);
      }
      else
      {
        // Saved by a firmware built for the other code length
        reportNotRun(USE6DigitCode ? "the panel code saved for this user doesn't have 6 digits"
                                   : "the panel code saved for this user doesn't have 4 digits",
                     user);
      }
      break;
    case usercore::OtpResult::Refused:
      // The same for a user that doesn't exist and for a wrong code, and without a name
      trc(F("User or one-time code not accepted"));
      reportNotRun("user or one-time code not accepted", NULL);
      break;
    case usercore::OtpResult::Used:
      trc(F("One-time code already used"));
      reportNotRun("one-time code already used, wait for the next one", user);
      break;
    case usercore::OtpResult::Locked:
      trc(F("User locked"));
      sendMQTT(root_topicStatus,
               String("{\"status\":\"Command not run: user locked\",\"user\":\"") + user + "\",\"minutes_left\":" +
                   String(lockMinutes) + "}",
               false);
      break;
    case usercore::OtpResult::LockedNow:
      trc(F("User locked after wrong one-time codes"));
      sendMQTT(root_topicStatus,
               String("{\"status\":\"User locked after wrong one-time codes\",\"user\":\"") + user +
                   "\",\"minutes\":" + String(lockMinutes) + "}",
               false);
      break;
    case usercore::OtpResult::NotAllowed:
      trc(F("Command not allowed for this user"));
      reportNotRun("not allowed for this user", user);
      break;
    case usercore::OtpResult::Unreadable:
      trc(F("User can't be read on this board"));
      reportNotRun("this user can't be read on this board, save it again in the portal", user);
      break;
    case usercore::OtpResult::NotKept:
      trc(F("One-time code couldn't be kept as used"));
      reportNotRun("the one-time code couldn't be recorded as used", user);
      break;
  }
  return run;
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
  bool run = false;
  if (data.byUser)
  {
    // In a user's name, with a one-time code: the panel code comes from the bridge's users
    run = authorizeUserCommand(data);
  }
  else if (!panelCodeCommandsAllowed())
  {
    // Not even a login, whatever the code: see the Users page
    trc(F("Command with a panel code, not run: they are switched off"));
    reportNotRun(usersFileUnreadable() ? "the saved users can't be read, save the portal's Users page"
                                       : "commands with a panel code are switched off",
                 NULL);
  }
  else if (!data.codeValid)
  {
    // Not even a login: a made-up code would count as a wrong one, toward a keypad lockout
    trc(F("Command without a valid code, not run"));
    sendMQTT(root_topicStatus, USE6DigitCode ? "{\"status\":\"Command not run: the code must have 6 digits\"}"
                                             : "{\"status\":\"Command not run: the code must have 4 digits\"}",
             false);
  }
  else
  {
    run = true;
  }

  if (run && data.command == paradox::kCmdSetDate)
  {
    scheduleSetDate(data);
  }
  else if (run)
  {
    runPanelCommand(data);
  }
  paradox::wipeMemory(&data, sizeof(data));
}

// The queued messages, in order, then the follow-up. Reports the messages that were dropped.
//
// At most a queue's worth of messages per call, then back to the main loop, which calls again. Answering a
// message publishes, and publishing lets the next message in: with messages arriving as fast as they are
// answered, "until the queue is empty" would never come. Messages that are refused don't touch the panel, so
// nothing would read the panel's bytes meanwhile (its events would be lost once the receive buffer is full),
// and the portal and OTA updates would stand still too.
static void runQueued(){
  unsigned int messageLength;
  reportDroppedMessages();  // may deliver more messages
  for (int handled = 0; handled < InQueueLength && takeQueuedMessage(currentMessage, messageLength); handled++)
  {
    handleMessage(currentMessage, messageLength);
    paradox::wipeMemory(currentMessage, sizeof(currentMessage));
    reportDroppedMessages();
  }
  runFollowUp();  // may deliver more messages
}

void handleInMessage(byte* payload, unsigned int length) {
  // Never run here: see queuedMessages
  queueMessage(payload, length);
  // The client keeps its buffer: the code would stay in it until a later message overwrites it
  paradox::wipeMemory(payload, length);
}

void runPendingCommands(){
  bool setDateDue = setDatePending && millis() - setDateQueuedAt >= setDateDelay;
  if (!setDateDue && queueCount == 0 && !hasDroppedMessages())
  {
    return;
  }
  if (setDateDue)
  {
    paradox::Command command = pendingSetDate;
    paradox::wipeMemory(&pendingSetDate, sizeof(pendingSetDate));
    setDatePending = false;
    runPanelCommand(command);
    paradox::wipeMemory(&command, sizeof(command));
  }
  runQueued();
}
