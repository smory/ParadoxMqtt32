# ParadoxMqtt32

ESP32 firmware that connects a Paradox Magellan/Spectra (MG/SP) alarm panel to an MQTT broker, typically the one of
Home Assistant. It reads the panel's serial bus (9600 baud, 37-byte frames), publishes zone, arm and trouble events,
and accepts commands: arm, disarm, bypass, PGM, panel status and setting the panel clock.

Fork of [maragelis/ParadoxMqtt32](https://github.com/maragelis/ParadoxMqtt32). The upstream wiki explains the
event groups and sub-groups.

## Hardware

- An ESP32 development board (built for the ESP32 DevKit V1).
- The panel's serial connector (TX, RX, GND) to the ESP32's UART2: panel TX to **GPIO16 (RX2)**, panel RX to
  **GPIO17 (TX2)**, and a common ground.
- The panel's serial lines are 5 V and the ESP32 is 3.3 V, so use a **bidirectional level converter**: low side from
  the ESP32's 3V3, high side from a real 5 V supply, all grounds shared. On some boards the `5V`/`VIN` pin doesn't
  output 5 V unless USB is connected.
- Power: for example a buck converter from the panel's AUX output (about 13.8 V) down to 5 V into the board's
  `VIN`. Connect the ground to a pin labelled `GND` (not `CMD`, which is the flash bus).

## Building and flashing

The project uses [PlatformIO](https://platformio.org/).

```sh
pio run                                          # firmware -> .pio/build/esp32doit-devkit-v1/firmware.bin
pio run -e debug                                 # with panel debugging (see Debugging)
pio run -t upload --upload-port <serial port>    # first flash over USB
pio test -e native                               # unit tests, on the computer
```

After the first flash, updates can go over Wi-Fi with ArduinoOTA (hostname `paradox32CTL`, port 3232), for example:

```sh
python3 ~/.platformio/packages/framework-arduinoespressif32/tools/espota.py \
  -i <board IP> -I <this computer's IP> -p 3232 -f .pio/build/esp32doit-devkit-v1/firmware.bin
```

The firmware version is the short git commit hash of the build (with `-dirty` for uncommitted changes). The bridge
reports it at start on the status topic (`{"firmware":"SYSTEM <version>"}`) and in Home Assistant.

`platformio.ini` pins the platform to an exact version, `espressif32@9.0.0` (Arduino core 4.0, ESP-IDF 6.1), so a
build doesn't change with a new release. The flash layout is in `partitions.csv`: two 1.875 MB app slots for OTA,
128 KB SPIFFS for the settings and 64 KB for a core dump. The firmware fills about two thirds of an app slot.

**Updating a board flashed with an older build** (1.25 MB app slots, for example any build on Arduino core 1.0.6):
OTA updates can't change the flash layout, so flash the board once over USB, after erasing it:

```sh
pio run -t erase --upload-port <serial port>
pio run -t upload --upload-port <serial port>
```

The board then starts like a new one: set up Wi-Fi and MQTT again in the setup portal (see Setup). Without the erase,
it would keep its Wi-Fi but lose the MQTT settings, and wait for the default broker instead of opening the portal.

## Setup

1. On its first start the board opens a Wi-Fi access point **paradox32CTL** (password `configParadox32`).
2. Connect to it and open http://192.168.4.1. Choose your Wi-Fi and enter the MQTT broker address (the portal won't
   save without it), port, user and password. The board saves them and joins your Wi-Fi.
3. The board connects to the broker and publishes `paradox32CTL/LWT` = `ON`.

If the board can't join the Wi-Fi at start, it opens the access point for 180 s and then restarts. It also opens it
when the MQTT server or port is empty; leave the Wi-Fi fields empty there to keep the saved network (the board saves
the settings and restarts on it). To change the settings later, send `resetwifi=1` to the in topic (or erase the
flash).

The portal never shows a saved MQTT password: its field shows `********` instead. Leave that as it is to keep the
password, or clear the field to remove it.

### Settings in `src/main.h`

| Setting | Default | Meaning |
|---|---|---|
| `Hostname` | `paradox32CTL` | MQTT topic prefix, access point, mDNS and OTA name (at most 15 characters) |
| `TZ_INFO` | Central Europe | Time zone for `setdate`, as a POSIX TZ string (examples in the file) |
| `USE6DigitCode` | false | Use 6-digit user codes |
| `Hassio` | 1 | Publish the Home Assistant topics (`hassio/...`) |
| `UseHassDiscovery` | 1 | Home Assistant MQTT discovery (needs `Hassio`); `HassDiscoveryPrefix` if you changed Home Assistant's prefix |
| `HomeKit` | 1 | Publish the HomeKit/Homebridge topics |
| `SendAllE0events` | 1 | Publish every panel event on the out topic |
| `usePartitions` | 0 | Put the partition in the zone topics and handle partition 1 |
| `ArmStateRefresh` | 0 | Publish the arm state every N seconds (at least 30; 0 = off) |

## MQTT topics

All topics start with the hostname (`paradox32CTL`).

### General

| Topic | Retained | Content |
|---|---|---|
| `paradox32CTL/LWT` | yes | `ON` while the bridge is connected, `OFF` otherwise |
| `paradox32CTL/out` | no | Every panel event: `{"DTofEvent":"26/12/19 13:36","event":1,"sub_event":3,"partition":0,"sub_eventD":"","eventD":"Zone open","data":"<zone label>"}` |
| `paradox32CTL/in` | | Commands (see Commands) |
| `paradox32CTL/status` | no | Bridge messages, for example `{"status":"System Ready"}`, `{"status":"Problem connecting to panel"}`, `{"status":"No reply to command"}`, `{"status":"Panel rejected command","code":1}` |
| `paradox32CTL/status/ACFailure` | no | `{"ACfailure":true}` when mains power fails, `false` when it is back |
| `paradox32CTL/status/PanelStatus0` | no | Reply to `panelstatus` 0: troubles (`Timer_Loss`, `PowerTrouble`, `ACFailureTrouble`, `BatteryTrouble`, `TelephoneLineTrouble`) and voltages in volts: `InputVoltage` (from the transformer), `BatteryVoltage`, `DCVoltage` (AUX output). The raw levels are in `ACInputDCVoltageLevel`, `BatteryDCVoltage` and `PSUDCVoltage` (DC output) |
| `paradox32CTL/status/ZoneStatus` | no | Reply to `panelstatus` 0: open zones, in four messages `{"Z1":0,...,"Z8":0}` to `Z32` |
| `paradox32CTL/status/N/PanelStatus1` | no | Reply to `panelstatus` 1, per partition N: `Fire`, `Audible`, `Silent`, `AlarmFlg`, `StayFlg`, `SleepFlg`, `ArmFlg`, `zoneisbypassed` |

### Home Assistant

| Topic | Retained | Content |
|---|---|---|
| `paradox32CTL/hassio/zoneX` | yes | Zone X (1-32): `ON` (open) or `OFF`. With `usePartitions`: `paradox32CTL/hassio/<partition>/zoneX` |
| `paradox32CTL/hassio/zoneX/attributes` | yes | The zone's label and type from the panel: `{"label":"<zone label>","zone_type":9,"zone_type_friendly":"Instant (Sleep/Full Arm)"}`. Published with the zone's first event after a start, and with a later event when the label or the type has changed. The type is left out until the zone definitions are known |
| `paradox32CTL/hassio/Arm/N` | yes | Partition N (0, or 1 with `usePartitions`): `disarmed`, `armed_home` (stay), `armed_night` (sleep), `armed_away`, `pending` (exit delay), `triggered` |
| `paradox32CTL/hassio/ArmUser` | no | Who armed or disarmed: `{"text":"Disarmed by <user label>","action":"disarmed","user":7,"label":"<user label>","partition":0,"time":"26/12/19 21:54"}`. For special arming and disarming (auto-arming, keyswitch, software) `text` says how instead, without `user` and `label` |

### HomeKit (Homebridge)

| Topic | Retained | Content |
|---|---|---|
| `paradox32CTL/HomeKit/zoneX` | no | `{"zone":3,"zoneName":"<zone label>","partition":0,"state":true}` |
| `paradox32CTL/HomeKit/N/armState` | no | `{"SecuritySystemCurrentState":3}`, and `{"SecuritySystemTargetState":...}` when an arm or disarm command arrives (0 stay, 1 away, 2 night, 3 disarmed, 4 alarm) |

## Home Assistant

The bridge announces itself through [MQTT discovery](https://www.home-assistant.io/integrations/mqtt/#mqtt-discovery),
so no YAML is needed. Two devices appear:

**Paradox bridge** (this ESP32): firmware = the bridge's git version, with a diagnostic **Connection** sensor (from
the LWT).

**Paradox alarm** (connected via the bridge): model and firmware of the panel, for example MG5050 and 4.92 (build 4).
The bridge learns them at its first login (the first command with a valid code) and keeps them in flash; until then
the model shows as "Paradox panel". The device has:

- **Alarm** (alarm control panel) for partition 0, and partition 1 with `usePartitions`. Home Assistant asks for the
  code on every arm and disarm and sends it as a normal command to the in topic; the panel checks it. Night arm
  uses the panel's sleep mode and shows as armed night. The exit delay shows as arming.
- **Zone N** (binary sensor) for each zone the panel uses. Names are generic: rename them in Home Assistant and set
  "Show as" (door, motion ...). Fire, gas, heat, water, freeze, panic and hold-up zones get a matching class.
  Once the zone has sent an event, its label from the panel shows as the attribute `label`, and its type as
  `zone_type` (the panel's number) and `zone_type_friendly` (Paradox's name for it). The name says in which arm
  modes the zone is armed: "Instant (Sleep/Full Arm)" is armed in sleep and full arm and not in stay; without a mode,
  as in "Instant" or "Entry Delay 1", it is armed in all of them. Note that the labels (usually room names) and
  types (which zones an arm mode leaves unarmed) are then stored on the broker (retained) and in Home Assistant's
  database and backups.
- **Last arm/disarm** (sensor) from `hassio/ArmUser`, with the user, action and time as attributes. It isn't
  retained, so it is empty after a Home Assistant restart until the next arm or disarm. Arming and disarming
  from Home Assistant show as done through software; Home Assistant's logbook shows which of its users did it.

All of the panel's entities are unavailable while the bridge is offline. The bridge publishes the discovery messages when it
connects, when Home Assistant restarts, and when the zones change.

Which zones are in use comes from the panel's zone definitions (zone types only, no labels). The panel allows that
read only after a login, so the bridge reads them after the first command with a valid code after each start (for
example `panelstatus`) and keeps them in flash for the next start. Until then only the alarm panel and the sensor
appear. Send `readzones` to read them again after changing zones on the panel.

### Broker access (ACL)

The in topic carries alarm codes, so restrict the bridge's topics to the bridge and Home Assistant. With the
Mosquitto add-on's access control list, the bridge's user needs:

```
user <bridge user>
topic readwrite paradox32CTL/#
topic write homeassistant/+/paradox32CTL/#
topic read homeassistant/status
```

Home Assistant's user needs to read `paradox32CTL/#` and write `paradox32CTL/in` (for the alarm panel). Give no
other user access to `paradox32CTL/#`.

## Commands

Commands go to `paradox32CTL/in` as JSON:

```json
{"password":"1234","Command":"arm","Subcommand":"0"}
```

`password` is a user code of the panel (4 digits, or 6 with `USE6DigitCode`). Create a separate panel user for
the bridge rather than using your own code. A command without such a code is not run and reaches the panel in no
form; the status topic says so.

| Command | Subcommand | What it does |
|---|---|---|
| `arm` | partition (0-1) | Arm away |
| `stay` | partition | Arm stay |
| `sleep` | partition | Arm sleep |
| `disarm` | partition | Disarm |
| `bypass` | zone number - 1 (0-31) | Toggle the bypass of a zone |
| `PGM_ON`, `PGM_OFF` | PGM output (0-31) | Switch a PGM output |
| `panelstatus` | `0` | Troubles, voltages and open zones (status/PanelStatus0, status/ZoneStatus) |
| `panelstatus` | `1` | Arm and alarm flags of both partitions (status/N/PanelStatus1) and the arm state |
| `armstate` | | Publish the current arm state again |
| `setdate` | | Set the panel clock from NTP (time zone `TZ_INFO`), at the next full minute (see below) |
| `readzones` | | Read the zone definitions again (Home Assistant discovery) |

A missing `Subcommand` is 0. HomeKit's `SecuritySystemTargetState` (0 stay, 1 away, 2 night, 3 disarm) can replace
`Command`.

The panel's clock takes hours and minutes only, and a set time starts its minute at 0 seconds. So `setdate` waits for
the next full minute (at most 60 s; the status topic says how long), and the panel clock ends up exact to about a
second. Other commands run as usual meanwhile. When the panel took the time, the status topic gets
`{"status":"Panel clock set","time":"2026-12-20 13:15"}`.

The panel checks the code when the bridge logs in. A command with a different code than the one that opened the
current session makes the bridge log in again, so the code of every command is checked. The login frame with the
code is sent once only, also when no reply comes (the reply to a wrong code can get lost), and control commands are
never resent (bypass toggles), because repeated wrong codes can lock the keypad. Problems are reported on the status
topic.

Messages that arrive while a command runs wait in a queue of 4 and run after it. Messages longer than 256 bytes and
messages beyond a full queue are dropped, and once the command is done the status topic reports them, for example
`{"status":"Bridge busy, command dropped","count":2}`.

### Bridge settings

Plain text messages on the in topic:

| Message | Effect |
|---|---|
| `trace=1`, `trace=0` | Trace output on the USB serial port (UART0, 9600 baud). Codes are never printed |
| `ota=1`, `ota=0` | Allow or block OTA updates until the next restart (default allowed) |
| `sendeventdescriptions=1`, `sendeventdescriptions=0` | Event descriptions (`eventD`, `sub_eventD`) in the out messages |
| `resetwifi=1` | Clear the Wi-Fi settings and restart into the setup access point |
| `baud=<rate>` | Debug build only: change the panel serial speed until the next restart |

## Security

- The in topic carries alarm codes and accepts commands: restrict it with the broker's ACL (see above).
- MQTT runs without TLS, so codes cross the network in plain text. Keep the bridge and the broker on a trusted
  network, away from guest and IoT devices.
- OTA updates have no password. Anyone on the network can flash the board while OTA is allowed; send `ota=0` to
  block it until the next restart.
- The setup access point uses a fixed password (`configParadox32`). It only opens when the board can't join Wi-Fi
  or a required setting is empty, and it never shows the saved MQTT password.

## Debugging

The debug build (`pio run -e debug`) publishes every frame from the panel as hex on `paradox32CTL/status/raw`,
with milliseconds since boot and labels: `loop` (event), `quick` (reply to a command), `sent` (first 4 bytes of a
frame to the panel; never more, because the login frame carries the code), `quick-timeout`, `resync` and others.
Otherwise it behaves like the normal build.

## Development

- `src/`: the firmware. `main.cpp` (setup and loop), `main.h` (settings), `PanelLink` (serial frames), `PanelCommands`
  (login, status, control, set date), `PanelEvents` (panel events), `ArmState`, `Zones` (zone definitions),
  `Discovery` (Home Assistant), `CommandHandler` (in topic), `Mqtt`, `BridgeSettings` (settings in the portal and
  `/config.json`), `SetupPortal` (WiFiManager portal), `NetworkSetup` (Wi-Fi and MQTT start-up, HTTP/mDNS, OTA),
  `ParadoxEvents` (event descriptions).
- `lib/ParadoxProtocol`: frame layouts, status and zone parsing, labels and command parsing. `lib/HassDiscovery`:
  the discovery messages. `lib/PortalCore`: the portal's lock, password rules, form fields and HTML. All without
  Arduino dependencies.
- `test/`: unit tests for these libraries, run on the computer with `pio test -e native`.

### Adding to the setup portal

- **A setting:** give it a buffer (a `char` array) and add one line to `kSettings` in `src/BridgeSettings.cpp`: its
  key in `/config.json`, label, default, buffer, whether it is required (the portal won't save without it), its type
  (`SettingText`, or `SettingPassword` for a hidden field with a Show Password checkbox that never shows the saved
  value) and extra input attributes (for example `placeholder='1883'`). The portal shows a field for it and saves it
  in `/config.json`. Never rename a key: the files on the boards use it.
- **A page:** register a handler with `addPortalPage("/path", "Title", handler)` before `setup_wifi()` runs. The page
  gets a button in the portal menu; `sendPortalPage()` answers in the portal's style. See `src/SetupPortal.h`.

The portal only runs while the board isn't connected (see Setup), so its pages aren't reachable in normal operation.

Frame layouts follow [Paradox Alarm Interface](https://github.com/ParadoxAlarmInterface/pai).

## Changes in this fork

- Home Assistant MQTT discovery (alarm panel, zones in use, last arm/disarm), zone definitions read from the panel,
  `readzones` command, `hassio/ArmUser` topic.
- Security: the code of every command is checked by the panel (before, any code worked while a session was open),
  commands without a valid code never reach the panel, and the frame with the code is never sent twice; the MQTT
  password is no longer written to the panel's serial bus or shown in the setup portal; codes are never printed in
  trace output and are cleared from memory after use.
- Voltages in volts, and the battery and DC raw levels fixed (they were swapped).
- Reliable panel communication: checked frames with resync, events handled while waiting for a reply, no command
  sent while the panel is sending, timeouts instead of hangs, a larger receive buffer, retry for status reads,
  faster login, and fixed login and `setdate` frames.
- The MQTT broker set in the setup portal is used (it was ignored), and `setdate` handles daylight saving time.
- Fixed memory corruption on bypass and PGM commands and a buffer overflow when publishing.
- Code split into modules, with unit tests.
- Arduino core 4.0 (platform `espressif32` 9.0.0), ArduinoJson 7 and WiFiManager 2.0.17. SSDP (UPnP discovery) is
  removed: nothing used it. The setup portal can take new settings and pages, and it opens when the MQTT server is
  empty (before, the board restarted in a loop).
- The bridge keeps running while the MQTT broker can't be reached (before, it waited for the broker and did nothing
  else, not even an OTA update).

## Upstream release log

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
