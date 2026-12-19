# ParadoxMqtt32

This project uses an ESP32 to read the events of the serial bus on Paradox alarm systems and send them to an MQTT server

## Making a connection

Connect the panel:
-Connect Alarm system serial to ESP32 using RX2/TX2 of ESP32<br>


## Arduino IDE settings

Set the _Hassio_ flag to _1_ for Home assistant, and check out the wiki (Home Assistant in V2)
        
The 37 byte message is broken down into a json message with "Event Group" and "Sub-group", and one more dummy attribute which is the zone/partition label.

See the wiki for more info on Groups and Sub-groups

After flashing the ESP board, connect to it's Wi-Fi (_paradox32CTL_ password: configParadox32), open the 192.168.4.1 IP address in your browser, input your Wi-Fi credentials and MQTT server address. That's all.  


### MQTT Topics 

| Topic              | Notes                     |
|--------------------|---------------------------|
| paradox32CTL/out    | All alarm event messages  |
| paradox32CTL/status | The program messages      |
| paradox32CTL/status/ACFailure| ACFailure if true there is a ACFailure|
| paradox32CTL/status/PanelStatus0 | Reply to `panelstatus` 0: troubles, and voltages in volts: `InputVoltage` (from the transformer), `BatteryVoltage`, `DCVoltage` (AUX output). The raw levels are in `ACInputDCVoltageLevel`, `BatteryDCVoltage` and `PSUDCVoltage` (DC output) |
| paradox32CTL/in     | Input topic               |

### HomeAssistant MQTT Topics

| Topic                       | Notes                                                     |
|-----------------------------|-----------------------------------------------------------|
| paradox32CTL/hassio/zoneX   | Zone X (1-32): ON (open) or OFF. Retained. With `usePartitions`: paradox32CTL/hassio/y/zoneX |
| paradox32CTL/hassio/Arm/y   | Gives values: disarmed, armed_home, armed_away, pending (exit delay), triggered. Retained |
| paradox32CTL/hassio/ArmUser | Who armed or disarmed, as JSON (not retained): `{"text":"Disarmed by <user>","action":"disarmed","user":7,"label":"<user label>","partition":0,"time":"26/12/19 21:54"}`. For special arming and disarming (auto-arming, keyswitch, software) `text` says how instead, without `user` and `label` |
    y is the partition always 0 in single partition systems

### Home Assistant discovery

The bridge announces itself to Home Assistant through
[MQTT discovery](https://www.home-assistant.io/integrations/mqtt/#mqtt-discovery), so no YAML is needed. A device
"Paradox alarm" appears with:

- **Alarm** (alarm control panel) for partition 0, and partition 1 with `usePartitions`. Home Assistant asks for the
  code on every arm and disarm and sends it as a normal command to the in topic. The panel checks the code.
  Night arm uses the panel's sleep mode; Home Assistant then shows it as armed home, like the hassio/Arm topic.
- **Zone N** (binary sensor) for each zone the panel uses. Names are generic: rename them in Home Assistant and set
  "Show as" (door, motion ...). Fire, gas, heat, water, freeze, panic and hold-up zones get a matching class.
- **Last arm/disarm** (sensor) from paradox32CTL/hassio/ArmUser, with the user, action and time as attributes.

All of them are unavailable while the bridge is offline (LWT OFF).

Which zones are in use comes from the panel's zone definitions (zone types only, no labels). The panel allows that
read only after a login, so the bridge reads them after the first command with a valid code after each start, for
example `panelstatus`, and keeps them in flash for the next start. Until then only the alarm panel and the sensor
appear. Send `readzones` to read them again after changing zones on the panel.

Set `UseHassDiscovery` to 0 in `main.h` to turn discovery off (`HassDiscoveryPrefix` if you changed Home Assistant's
prefix).

#### Broker access (ACL)

If your broker restricts topics per user (recommended: the in topic carries alarm codes), the bridge's user needs:

```
user <bridge user>
topic readwrite paradox32CTL/#
topic write homeassistant/+/paradox32CTL/#
topic read homeassistant/status
```

and Home Assistant's user needs to read `paradox32CTL/#` and write `paradox32CTL/in` (for the alarm panel). Give
no other user access to `paradox32CTL/#`.


### Sending commands

The command payloads are in JSON. Template:
```json
{
 "password":"1234",
 "Command":"arm",
 "Subcommand":"0"
}
```
The password is the user's 4/6 digit password.
set USE6DigitCode true in main.h file

The panel checks the code when the bridge logs in. A command with a different code than the one that opened the
current session logs in again, so every command's code is checked. A wrong code is never retried (repeated wrong
codes can lock the keypad).

A command can be any of the following:
- arm
- disarm
- sleep
- stay
- bypass
- armstate
- panelstatus
- setdate
- PGM_ON
- PGM_OFF
- readzones (reads the zone definitions again, for Home Assistant discovery)
	
#### Subcommands depending on the main command
	
| Main Command     | Subcommand                     |
|------------------|--------------------------------|
| arm,sleep,disarm | 0-1 partition                  |
| bypass           | 0-31 zone number -1   |
| panelstatus      | '0' panel data                 |
| panelstatus      | '1' Partition state & zone status|

### Development

```sh
pio run            # firmware
pio run -e debug   # with panel debugging: raw frames on paradox32CTL/status/raw
pio test -e native # unit tests of lib/ParadoxProtocol and lib/HassDiscovery, on the computer
```

### Release Logs
20210210
1. Added datetime to E0 message
2. code cleanup and bug fixes

20210208
1. Swaped out for tzapu/WiFiManager as ESP_Wifimanager was causing wifi dorps
2. Added support for 6 digit codes. 

202101
1. Added ACFailure topic. Can be used to get ACfailure events.

202012
1. Fixed partition reporting
2. Fixed bypass command not bypassing zones above 10
3. Fixed Setdate command, uses NTP to get date and sets panel date time.
4. Moved Status messages command to new topics under topic/status
5. Added partition to topics 
6. Many bugs squashed.
8. Fixed OTA (over the air) updating. 



20200126: 
1. Added ArmStatus: pending when exit delay 
2. Added Event 29 (because of change pending status to arm_away after exit delay) 

20190212:
- Added retain message on hassio/Arm topic<br>
- Added the ability to add credentials to mqtt.<br>
- Added Homekit topic for Homebridge plugin. (comming soon). <br>	
	
20190130: added PGM support (command "PGM_ON" subcomand "0-31)
  
20190114: V2 Live (Homeassistant)

20190104: Added wiki Node-red v2 flow 

20190103: Added v2 test branch (stable working) 

20180804: Wiki added Home Assistant Config (works with node-red) 

20180721: Changed to user based password, use the same 4 digit code used on panel for control. 



Continue reading the wiki for more information.

## Next Steps
1. Add homekit support
2. Add support for sim700 GSM so project can be used as gsm dialer.
3. Add ademco signaling for reporting station support.



