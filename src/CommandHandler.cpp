#include "CommandHandler.h"

#include <esp_wifi.h>

#include "ArmState.h"
#include "Log.h"
#include "Mqtt.h"
#include "Discovery.h"
#include "PanelCommands.h"
#include "PanelInfo.h"
#include "PanelLink.h"
#include "Zones.h"

static bool RunningCommand = false;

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
    if (doLogin(data.code) == ReplyTimeout)
    {
      // Only when the panel didn't answer. A rejected code is never retried:
      // repeated wrong codes can lock the keypad out.
      trc(F("No reply to login, trying once more"));
      publishRawBytes("retry login", NULL, 0);
      doLogin(data.code);
    }
    trc(PanelConnected ? "Panel logged in" : "Panel login failed");
  }

  // Only a session this command's code opened: PanelConnected alone can be set by another module's
  // log-on event while the login waits for its reply.
  if (!sessionOpenWithCode(data.code))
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
    trc(F("Command readzones"));  // read below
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

  // After the command, so it isn't delayed: the zone definitions, once per boot or on readzones,
  // and the panel model and firmware for Home Assistant when they changed
  readZoneDefinitionsIfNeeded(data.command == paradox::kCmdReadZones);
  if (takePanelInfoChanged())
  {
    publishDiscovery(false);
  }
}

void handleInMessage(byte* payload, unsigned int length) {
  if (RunningCommand)
  {
    trc("Command already Running exiting");
    return;
  }
  trc(F("Hey I got a callback "));
  // Conversion to a printable string
  payload[length] = '\0';

  // Never trace the payload: commands carry the user code.
  String progEvent = String((char *)payload);
  if (progEvent.indexOf("=") > 0)
  {
    handleSetting(progEvent);
    return;
  }

  trc(F("parsing Recievied Json Data"));
  paradox::Command data;
  if (!paradox::parseCommandJson((char *)payload, length, USE6DigitCode, data))
  {
    trc(F("Error parsing Json Command"));
    return;
  }
  trc(F("Json Data is ok "));
  RunningCommand = true;
  runPanelCommand(data);
  RunningCommand = false;
}
