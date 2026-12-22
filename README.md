# ParadoxMqtt32

ESP32 firmware that connects a Paradox Magellan/Spectra (MG/SP) alarm panel to an MQTT broker, typically the one of
Home Assistant, over plain MQTT, MQTT over TLS, or both. It reads the panel's serial bus (9600 baud, 37-byte
frames), publishes zone, arm and trouble events, and accepts commands: arm, disarm, bypass, PGM, panel status and
setting the panel clock.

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

After an OTA update the new firmware runs on trial until it has joined Wi-Fi and finished starting. If the board
restarts before that (a crash, or no Wi-Fi until the setup access point gives up), it goes back to the firmware it
ran before.

The firmware version is the short git commit hash of the build (with `-dirty` for uncommitted changes). The bridge
reports it at start on the status topic (`{"firmware":"SYSTEM <version>"}`) and in Home Assistant.

`platformio.ini` pins the platform to an exact version, `espressif32@9.0.0` (Arduino core 4.0, ESP-IDF 6.1), so a
build doesn't change with a new release. The flash layout is in `partitions.csv`: two 1.875 MB app slots for OTA,
128 KB SPIFFS for the settings and 64 KB for a core dump. The firmware fills about 70 % of an app slot.

**Updating a board flashed with an older build** (1.25 MB app slots, for example any build on Arduino core 1.0.6):
OTA updates can't change the flash layout, so flash the board once over USB, after erasing it:

```sh
pio run -t erase --upload-port <serial port>
pio run -t upload --upload-port <serial port>
```

The board then starts like a new one: set it up again (see Setup). Without the erase, it would keep its Wi-Fi but
lose the MQTT settings.

**Updating from a build that kept the MQTT login as plain text** (any build before encrypted MQTT) needs nothing:
the bridge keeps its settings, and once the new firmware has started properly it rewrites `/config.json` with the
user name and password encrypted (status message `MQTT login is now kept encrypted`). Going back to such an older
build afterwards works, but that build can't read the encrypted login: enter it again in its portal.

## Setup

1. On its first start the board opens a Wi-Fi access point **paradox32CTL** (password `configParadox32`).
2. Join it. Phones then offer the portal by themselves; otherwise open http://192.168.4.1.
3. No portal password is set yet: leave the password field empty and choose **Unlock**.
4. Fill in the **Setup** page and save: a portal password (at least 6 characters; the page can't be saved without
   one), your Wi-Fi network and the MQTT broker: the unencrypted connection, the encrypted one, or both (see
   MQTT brokers).
5. The board restarts, joins your Wi-Fi, connects to the broker and publishes `paradox32CTL/LWT` = `ON`.

If the board can't join its Wi-Fi network within 30 s of a start, it opens the access point again. When the portal
there isn't used for 180 s, the board restarts and tries the network again.

### The portal

From then on the same portal is on your network, at http://paradox32ctl.local or the board's IP address, with the
pages **Status**, **Wi-Fi**, **MQTT**, **Zones**, **Settings** and **Password**. It can be reached over HTTPS as
well, or over HTTPS only: see The Settings page.

- The portal is locked. The portal password unlocks it for the browser it was entered in. It locks again when it
  isn't used for 5 minutes (and 30 minutes after unlocking at the latest), **when something is saved**, and with
  the **Lock** button.
- After 5 wrong passwords the next try has to wait: 30 s, then twice as long each time, up to 15 minutes.
- Saving the Wi-Fi, MQTT or Settings page restarts the bridge, which then uses what was saved. Saving the
  **Zones** page takes effect at once, without a restart.
- A saved MQTT password is never shown. Leave its field empty to keep it, or tick *Remove the saved one*.
- While no broker is connected, the bridge stays on the network, and the Status page says for each connection why.
- `resetwifi=1` on the in topic makes the bridge forget its Wi-Fi network and open the access point. The portal
  there needs the portal password too.

**A board without a portal password** (updated from a firmware that had none): the portal accepts an empty
password and then shows only the page that sets one. Do that right after the update: until then, anyone on your
network can set it. At every start the bridge publishes `{"status":"Portal password not set"}` on the status topic
as a reminder.

**A lost portal password** can't be read back or reset. Erase the board (`pio run -t erase`), flash it and set it up
again.

### The Zones page

The **Zones** page lists every zone the panel uses, as "Zone N" with its label from the panel. The bridge learns
a zone's label from the zone's events (the panel sends it with each one) and keeps it in flash, so a zone shows
its label once it has opened or closed for the first time, and after a restart too. For each zone you can:

- **Untick it** to switch it off. The bridge then publishes nothing when the zone opens or closes: not on
  `hassio/zoneX` and `HomeKit/zoneX`, and not on `out` either. It removes what the broker retains of the zone
  (its last state and its attributes) and removes the zone from Home Assistant. Tick it again and the zone is
  announced again, with the state the bridge last saw (it keeps following a zone that is switched off). A zone
  that hasn't opened or closed since the bridge started shows as unknown until it does.
- **Set its sensor kind** (Not specified, Motion, Door, Window, Other), which sets the Home Assistant
  `device_class` so the right icon shows. The panel's zone type describes how a zone arms, not what the sensor is,
  so the kind can't be read from the panel: it is not specified until you choose it. A zone whose kind isn't
  specified gets the class its zone type implies, if any (that tells for fire, gas, heat, water, freeze and panic
  zones only). Other means no class at all.

The card below the list chooses which attributes are published with every zone: the **label**, the **zone type**
(the panel's number) and the **zone type name**. An attribute that is unticked is also removed from what the broker
retains: at once for the zones whose label the bridge knows, and for all zones when the label itself is unticked.

**Label** counts for everything the bridge publishes, not only for the attributes. Unticked, a zone's label is
left out of the panel's events on `out` (the `data` field is then empty for every event that is about a zone:
opening and closing, bypass, alarm, tamper, low battery and so on) and of `HomeKit/zoneX` (`zoneName` is empty).
Labels of other events, such as the user who armed, are not the zones' and stay.

Saving the page takes effect at once, without a restart, and needs no panel code: the page only decides what the
bridge publishes. While no broker is connected, the change reaches the broker when it connects. The settings are
kept in `/zoneconfig.json`, the labels in `/zonelabels.json` (as plain text, like the zone types in `/zones.json`).

Not affected: what else the panel reports of a zone that is switched off (an alarm, a tamper, a bypass) is still
sent on `out`, and the reply to `panelstatus` on `status/ZoneStatus` still lists every zone. Removing a zone from
Home Assistant removes its entity there; whether a name or an area you gave it comes back when the zone is switched
on again depends on Home Assistant.

### The Settings page: HTTP and HTTPS

The **Settings** page decides how a browser reaches the portal:

- **HTTP (unencrypted)**, on by default: http://paradox32ctl.local. Everything typed and shown crosses the
  network as plain text, the portal password included.
- **HTTPS (encrypted)**, off by default: https://paradox32ctl.local. Needs a certificate (below).

Either can be switched off, but never both: the page refuses that, because the portal is the only way to switch
one on again. While HTTP is switched off, an `http://` address still answers, with nothing but the way to the
`https://` one. An unlock counts only for the way it was made: unlocked over HTTPS, the portal stays locked over
HTTP, and the other way round.

To get to HTTPS only, switch HTTPS on first (HTTP stays on), open the portal at its `https://` address, and
switch HTTP off there. The page takes "HTTP off" only from a form that came over HTTPS: that shows that HTTPS
works, on this board and in your browser, before it is the only way in.

The same goes for a new certificate, made by the bridge or your own: the page takes it only together with "HTTP
on", also while HTTPS is the only way in, because no browser has got through with the new one yet. So to change
the certificate of a bridge that is on HTTPS only, switch HTTP on in the same form, open the portal over HTTPS
after the restart (now with the new certificate), and switch HTTP off there again.

Three more things keep the bridge from locking you out:

- If HTTPS is the only one switched on but can't run (no certificate that this board can read, or the port
  can't be opened), the portal answers over HTTP after all. The Status page says so, and the status topic gets
  `{"status":"Portal HTTPS can't start, HTTP is on instead"}` at start.
- On the setup access point the portal answers over HTTP, and only over HTTP, whatever is set: phones open the
  setup page by themselves only that way. So the setting counts on your network, not on the bridge's own access
  point.
- That is also the way back if HTTPS is the only way in and stops working for you (a certificate your browser
  no longer takes, for example). Start the bridge where it can't join its Wi-Fi (or send `resetwifi=1`), join
  its access point, unlock the portal there and switch HTTP on again on the **Settings** page.

**The certificate** is what the bridge shows a browser to prove that it is the bridge. The page offers two kinds:

- *One made by the bridge.* The bridge makes a new key and a certificate signed with that key, for its host name,
  `<host name>.local`, its address at that moment and the access point's address, valid for 825 days (browsers of
  Apple refuse a longer time). Nobody else vouches for it, so a browser warns about it until you tell it to trust
  this one. Before you do, compare the fingerprint the browser shows with the **SHA-256 fingerprint** on the
  Settings page (read it there over HTTP, on your own network, before you open the `https://` address for the
  first time). *Show the certificate* gives the certificate as text: saved as a `.crt` file it can be added to
  the certificates a computer trusts. It is a server's certificate only: it can't sign other certificates, so
  trusting it doesn't let anyone who gets the bridge's key pose as another site. For the same reason phones
  don't take it as trusted (they take only a certificate authority's): there, go on past the browser's warning,
  or use a certificate of your own authority. The bridge needs the date to make one: it gets the time from the
  internet shortly after it starts. When its address changes, or the certificate runs out (the Status page warns
  30 days before), make a new one.
- *Your own certificate and key*, as PEM text: for example one signed by a certificate authority of your own that
  your devices already trust, which gives no warning at all. Paste the certificate made for the bridge first,
  then the certificates of the authorities between it and the one your devices trust, if any (at most four in
  all), and the certificate's private key without a passphrase. Taken are RSA keys of 2048 to 3072 bits and
  elliptic-curve keys (P-256, P-384); larger keys would keep the bridge busy for seconds with every connection.
  The certificate needs the names you open the portal by as subject alternative names, and has to be one for a
  server: if it has a key usage, that includes digital signatures, and if it has an extended key usage, that
  includes server authentication. The names can be others than the bridge's own, for example one that your
  router gives the bridge: the portal answers under every DNS name of its certificate (a name that starts with
  `*.` stands for any one label there, as in browsers), besides its host name, `<host name>.local` and its
  address. A request under any other name is sent on to the bridge's address. With `openssl`, for an authority
  in `ca.crt` and `ca.key`:

  ```sh
  openssl req -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -keyout bridge.key -out bridge.csr \
    -subj "/CN=paradox32CTL"
  printf 'subjectAltName=DNS:paradox32CTL,DNS:paradox32CTL.local,IP:<bridge-ip>\nextendedKeyUsage=serverAuth\n' > bridge.ext
  openssl x509 -req -in bridge.csr -CA ca.crt -CAkey ca.key -CAcreateserial -days 800 -extfile bridge.ext \
    -out bridge.crt
  ```

  Paste `bridge.crt` and `bridge.key`. A key pasted while the page is open over HTTP crosses the network
  unencrypted; the page says so. Safer: let the bridge make a certificate first, open the portal over HTTPS, and
  bring your own from there.

The private key is kept on the board encrypted with the board's key (like the MQTT logins, see Security) and is
never shown again. The certificate and key are in `/portalcert.json`, the two switches in `/config.json`.

An HTTPS connection takes about 40 KB of the bridge's memory while it lasts, and its first handshake about half a
second of the bridge's time (more with an RSA key); the Status page shows the free memory. The bridge offers TLS
1.2 with cipher suites that make a fresh key for every connection (ECDHE with AES-GCM), and nothing older.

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

## MQTT brokers

The **MQTT** page of the portal has two connections. Switch on one of them or both:

| | Unencrypted | Encrypted (TLS) |
|---|---|---|
| Usual port (the default) | 1883 | 8883 |
| Server and port | its own | its own: the same broker's TLS port, or another broker |
| User name and password | its own | its own, or *Same user name and password as the unencrypted connection* |
| Longest values | server 253 characters, user name and password 128 each | the same |
| What can be read on the network | everything: messages, alarm codes in commands, the login | nothing |

With both on, both are equal: the bridge publishes everything to both brokers and takes commands from both. They
may be the same broker, for example to move from port 1883 to 8883 without a gap: a command that then arrives
twice runs once (a copy over the other connection within 10 s is dropped), and the `LWT` topic stays `ON` as long
as one of the two connections is up. When one connection is down, the other carries on. With both on, a broker
notices a bridge that has gone silent after 90 s (with one connection: after about 23 s) and then sets `LWT` to
`OFF`.

The user names and passwords are kept encrypted on the board (see Security). A kept password stays with its
broker: after a change to the settings that decide where a password is sent (server, port, the certificate, the
name in it, or *Same user name and password*), and when the unencrypted connection is switched on, the portal
asks for that password again.

### The broker's certificate

Before the bridge sends anything over the encrypted connection (the login included), it checks the broker's
certificate. There is no setting to skip that.

- **A certificate signed by a public certificate authority** (Let's Encrypt, a hosted broker): leave *Broker's
  certificate* empty. The firmware has the public authorities' certificates built in.
- **A self-signed certificate, or one signed by your own authority:** paste it (or your authority's certificate)
  into *Broker's certificate*, as PEM text: from `-----BEGIN CERTIFICATE-----` to `-----END CERTIFICATE-----`.
  A certificate isn't secret; the private key that belongs to it stays on the broker and is never pasted
  anywhere.
- **Several certificates** (up to 8, and 4096 characters in all), one after the other: the bridge accepts a broker
  that any one of them vouches for. That is the way to renew a certificate without a gap: paste the new one
  after the old one, change the broker over, and take the old one out later.

The certificate must be made for the server as you entered it: for the host name, or for the IP address if you
entered one. If it is made for another name, enter that name as *Name in the certificate*.

A self-signed certificate for a broker reached by name and by IP address, valid for ten years:

```sh
openssl req -x509 -newkey rsa:2048 -nodes -days 3650 -keyout broker.key -out broker.crt \
  -subj "/CN=<broker-name>" -addext "subjectAltName=DNS:<broker-name>,IP:<broker-ip>"
```

`broker.key` and `broker.crt` go to the broker, and the content of `broker.crt` into the portal. For Mosquitto:

```
listener 8883
certfile /path/to/broker.crt
keyfile /path/to/broker.key
```

(Home Assistant's Mosquitto add-on: put both files into the `ssl` folder and name them as `certfile` and `keyfile`
in the add-on's configuration; its TLS port is 8883.)

**Dates.** The portal refuses a new certificate that has expired, and the bridge stops using the encrypted
connection when the certificate in its settings expires (with several: when the last of them has). The MQTT page
can still be saved then, to switch the encrypted connection off or to paste a new certificate. From 30 days before, the
Status page warns, and the status topic gets `{"status":"MQTT certificate expires soon","days_left":12}` once a
day. The bridge needs the network time for this; until it has arrived (and on a network without internet access)
the dates aren't checked.
A limit of the SDK's TLS library: the dates of a certificate that the broker shows and that is only *signed by*
the one in the settings, or by a public authority, can't be checked. For a self-signed certificate the one in the
settings is the broker's own, so there the check is complete.

**When the encrypted connection doesn't come up,** the Status page says why: the server didn't answer, it didn't
answer as a TLS server (the wrong port), its certificate wasn't accepted (not the one in the settings or not made
for this server name), or the broker refused the login. The bridge tries again after 5 s, then every 15 s, and
after 10 failures once a minute. A try can keep the bridge busy for some seconds (longest when a server's name
can't be looked up: an IP address as the server avoids that); panel events wait meanwhile and are published
afterwards.

An encrypted connection needs roughly 40 KB of the board's memory while it is up (the Status page shows the free
memory).

## MQTT topics

All topics start with the hostname (`paradox32CTL`).

### General

| Topic | Retained | Content |
|---|---|---|
| `paradox32CTL/LWT` | yes | `ON` while the bridge is connected, `OFF` otherwise (the broker publishes that when the connection breaks) |
| `paradox32CTL/out` | no | Every panel event: `{"DTofEvent":"26/12/19 13:36","event":1,"sub_event":3,"partition":0,"sub_eventD":"","eventD":"Zone open","data":"<zone label>"}`. Not the opening and closing of a zone that is switched off on the Zones page, and `data` is empty for a zone's events while **Label** is unticked there |
| `paradox32CTL/in` | | Commands (see Commands) |
| `paradox32CTL/status` | no | Bridge messages, for example `{"status":"System Ready"}`, `{"status":"Problem connecting to panel"}`, `{"status":"No reply to command"}`, `{"status":"Panel rejected command","code":1}` |
| `paradox32CTL/status/ACFailure` | no | `{"ACfailure":true}` when mains power fails, `false` when it is back |
| `paradox32CTL/status/PanelStatus0` | no | Reply to `panelstatus` 0: troubles (`Timer_Loss`, `PowerTrouble`, `ACFailureTrouble`, `BatteryTrouble`, `TelephoneLineTrouble`) and voltages in volts: `InputVoltage` (from the transformer), `BatteryVoltage`, `DCVoltage` (AUX output). The raw levels are in `ACInputDCVoltageLevel`, `BatteryDCVoltage` and `PSUDCVoltage` (DC output) |
| `paradox32CTL/status/ZoneStatus` | no | Reply to `panelstatus` 0: open zones, in four messages `{"Z1":0,...,"Z8":0}` to `Z32` |
| `paradox32CTL/status/N/PanelStatus1` | no | Reply to `panelstatus` 1, per partition N: `Fire`, `Audible`, `Silent`, `AlarmFlg`, `StayFlg`, `SleepFlg`, `ArmFlg`, `zoneisbypassed` |

### Home Assistant

| Topic | Retained | Content |
|---|---|---|
| `paradox32CTL/hassio/zoneX` | yes | Zone X (1-32): `ON` (open) or `OFF`. With `usePartitions`: `paradox32CTL/hassio/<partition>/zoneX`. Published with each event of the zone, and again when a broker connects. Empty (nothing retained) for a zone that is switched off on the Zones page or that the panel doesn't use |
| `paradox32CTL/hassio/zoneX/attributes` | yes | The zone's label and type from the panel: `{"label":"<zone label>","zone_type":9,"zone_type_friendly":"Instant (Sleep/Full Arm)"}`, or fewer of them (see the Zones page). Published when a broker connects, once the bridge knows the zone's label, and with an event of the zone when they have changed. The type is left out until the zone definitions are known. Empty for a zone that isn't published |
| `paradox32CTL/hassio/Arm/N` | yes | Partition N (0, or 1 with `usePartitions`): `disarmed`, `armed_home` (stay), `armed_night` (sleep), `armed_away`, `pending` (exit delay), `triggered`. Published when it changes, and again when a broker connects, once the bridge knows it (from an event or a `panelstatus` 1 since its start) |
| `paradox32CTL/hassio/ArmUser` | no | Who armed or disarmed: `{"text":"Disarmed by <user label>","action":"disarmed","user":7,"label":"<user label>","partition":0,"time":"26/12/19 21:54"}`. For special arming and disarming (auto-arming, keyswitch, software) `text` says how instead, without `user` and `label` |

### HomeKit (Homebridge)

| Topic | Retained | Content |
|---|---|---|
| `paradox32CTL/HomeKit/zoneX` | no | `{"zone":3,"zoneName":"<zone label>","partition":0,"state":true}`. Not for a zone that is switched off on the Zones page; `zoneName` is empty while **Label** is unticked there |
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
- **Zone N** (binary sensor) for each zone the panel uses, unless it is switched off on the **Zones** page (see
  [The Zones page](#the-zones-page)). Its Home Assistant icon follows the sensor kind set on that page, or the
  panel's zone type while that isn't specified (fire, gas, heat, water, freeze, panic and hold-up zones get a
  matching class). Once the zone has sent an event, its label from the panel shows as the attribute `label`, and
  its type as `zone_type` (the panel's number) and `zone_type_friendly` (Paradox's name for it). Each of these
  three can be switched off for all zones on the Zones page. The type name says in which arm modes the zone is
  armed: "Instant (Sleep/Full Arm)" is armed in sleep and full arm and not in stay; without a mode, as in
  "Instant" or "Entry Delay 1", it is armed in all of them. Note that the labels (usually room names) and types
  (which zones an arm mode leaves unarmed) are then stored on the broker (retained) and in Home Assistant's
  database and backups. The bridge itself keeps the labels in its flash, whether they are published or not.
- **Last arm/disarm** (sensor) from `hassio/ArmUser`, with the user, action and time as attributes. It isn't
  retained, so it is empty after a Home Assistant restart until the next arm or disarm. Arming and disarming
  from Home Assistant show as done through software; Home Assistant's logbook shows which of its users did it.

All of the panel's entities are unavailable while the bridge is offline. The bridge publishes the discovery messages when it
connects, when Home Assistant restarts, and when the zones change (on the panel, or on the Zones page).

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
| `armstate` | | Publish the current arm state again (nothing while the bridge doesn't know it yet: `panelstatus` 1 reads it) |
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

Commands run one at a time, in the order they arrive, and never in the middle of a panel event that is being
published. Messages that arrive while a command runs wait in a queue of 4 and run after it. Messages longer than
256 bytes and messages beyond a full queue are dropped, and once the command is done the status topic reports them,
for example `{"status":"Bridge busy, command dropped","count":2}`.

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
- Over the unencrypted MQTT connection, codes and the MQTT login cross the network in plain text. Use the
  encrypted connection (see MQTT brokers) and switch the unencrypted one off, or keep the bridge and the broker on
  a trusted network, away from guest and IoT devices. The encrypted connection protects the way to the broker; who
  may read the topics on the broker is still the ACL's business.
- The encrypted connection uses TLS 1.2 and always checks the broker's certificate and the name in it. What it
  can't check is in "The broker's certificate" above (the dates of certificates signed by an authority).
- The MQTT user names and passwords are kept in `/config.json` encrypted with AES-256-GCM, with a key of this
  board (the same kind as for the portal password, below). So they are useless in a copy of the settings files and
  on another board. Each is padded to the same length, and only opens in its own place. The portal never shows a
  saved password, and doesn't send it anywhere new either: after a change of the server, the port or the
  certificate it has to be typed again. (Otherwise anyone at the unlocked portal could point the bridge at a
  server of their own and collect the password there.) This can't protect the unencrypted connection's password
  from someone on the network, who can read it there anyway. In the board's memory the login is plain: the bridge
  needs it to log in.
- OTA updates have no password. Anyone on the network can flash the board while OTA is allowed; send `ota=0` to
  block it until the next restart.
- The setup access point uses a fixed password (`configParadox32`). It only opens when the board can't join Wi-Fi,
  and its portal is locked like the one on the network.
- The portal password is never stored. Stored is a slow salted hash of it (PBKDF2-HMAC-SHA256, at least 5,000
  rounds: checking a password takes about 1.2 s on an ESP32), encrypted with AES-256-GCM. The AES key is derived (HKDF-SHA256) from a 256-bit
  random secret, which the board makes at its first start and keeps in the NVS part of the flash, and from the
  chip's factory MAC address. A firmware update over USB or OTA keeps the secret; erasing the flash removes it
  together with the settings. So the stored password is useless on another board, and so is a copy of the
  settings files without the board. (The MAC address alone would be a poor key: every Wi-Fi frame carries it.)
- The portal only answers requests addressed to the bridge (its host name, its address, or a DNS name of its
  HTTPS certificate), takes forms only from its own pages, and loads nothing from other sites.
- The private key of the portal's HTTPS certificate is kept in `/portalcert.json` encrypted in the same way, so
  the file alone, or on another board, lets nobody pose as the bridge. In the board's memory the key is plain:
  the bridge needs it for every connection. The browser's session cookie of an unlock over HTTPS is never sent
  over HTTP.
- What the portal password doesn't protect against:
  - Someone holding the board can read its whole flash over USB, the secret included. The ESP32's flash encryption
    would prevent that; it is a one-way setting of the chip and isn't used here.
  - Over HTTP the portal password crosses your network unencrypted, like MQTT. Use HTTPS and switch HTTP off
    (see The Settings page). The setup access point answers over HTTP, and only over HTTP, in any case.
  - With a certificate the bridge made itself, HTTPS protects only as far as you checked the certificate: a
    browser that is told to go on despite the warning, without comparing the fingerprint, can be talking to
    someone else on the network. A certificate from an authority your devices trust closes that gap.
  - Anyone on the network can start HTTPS connections, each of which costs the bridge about half a second of
    work. That slows the bridge down, as wrong passwords do; it doesn't let anyone in.
  - Anyone who can flash the board over OTA (see above) can replace the firmware and read everything on it.
  - Someone on the network can keep the portal's waiting time up by sending wrong passwords. Restarting the board
    clears it.

## Debugging

The debug build (`pio run -e debug`) publishes every frame from the panel as hex on `paradox32CTL/status/raw`,
with milliseconds since boot and labels: `loop` (event), `quick` (reply to a command), `sent` (first 4 bytes of a
frame to the panel; never more, because the login frame carries the code), `quick-timeout`, `resync` and others.
Otherwise it behaves like the normal build.

## Development

- `src/`: the firmware. `main.cpp` (setup and loop), `main.h` (settings), `PanelLink` (serial frames), `PanelCommands`
  (login, status, control, set date), `PanelEvents` (panel events), `ArmState`, `Zones` (zone definitions),
  `ZoneConfig` (the settings of the Zones page), `ZoneState` (each zone's state and label, and the zone topics),
  `Discovery` (Home Assistant), `CommandHandler` (in topic), `Mqtt` (the broker connections, unencrypted and over
  TLS), `BrokerCertificate` (the certificates the encrypted broker's is checked against), `BridgeSettings`
  (settings in the portal and `/config.json`), `Portal` (the web portal: lock, pages, forms), `PortalPages` (its
  own pages), `PortalAuth` (its password), `PortalServers` (the web servers the portal answers on: HTTP, HTTPS or
  both), `SecureWebServer` and `TlsSession` (the web server over TLS), `PortalCertificate` (the HTTPS certificate
  and its key, in `/portalcert.json`), `TlsIdentity` (reading, checking and making certificates), `DeviceCrypto`
  (keys bound to the board), `WifiLink` (saved network, setup access point), `NetworkSetup` (Wi-Fi and MQTT
  start-up, the web servers, mDNS, OTA), `ParadoxEvents` (event descriptions).
- `lib/ParadoxProtocol`: frame layouts, status and zone parsing, labels and command parsing. `lib/HassDiscovery`:
  the discovery messages. `lib/PortalCore`: the portal's lock, password rules, form fields, HTML, sealed text and
  the rules of how the portal is reached (HTTP, HTTPS, never neither).
  `lib/MqttCore`: the logic of the broker connections (retry times, messages that arrive twice, where a saved
  login may go, certificate dates, what to say when a connection fails). `lib/ZoneCore`: the zone settings and the
  learned zone labels, with their file formats. All without Arduino dependencies.
- `test/`: unit tests for these libraries, run on the computer with `pio test -e native`.

### Adding to the portal

- **A setting:** give it a buffer (a `char` array) and add one entry to `kSettings` in `src/BridgeSettings.cpp`:
  its group, name (also its key in `/config.json`: never rename one), label, help text, type (`Text`, `Password`,
  `Number`, `Checkbox`, `Certificates`), whether it is required, its longest value, the range of a number, its
  default, its buffer, whether it is kept sealed (a login: `/config.json` then holds it encrypted, under
  `<name>_sealed`), and the checkbox it is used with, if it only counts while that is ticked. The group's
  page shows it, checks what is entered and saves it.
- **A box or a page of settings:** a new `SettingGroup` (a box with a heading) or `SettingPage` in the same file.
  A page gets its menu entry by itself, and can have a check of its own for rules that span several settings.
- **Another kind of form:** its fields as a `FormPart` (write, check, apply) on a `FormPage`. **Any other page:** a
  `PortalPage`. Add either with `addPortalPage()` in `startPortal()` (`src/PortalPages.cpp`). See `src/Portal.h`.
- **Another kind of field** (a list, for example): `FieldType` in `lib/PortalCore/src/PortalForm.h`.
- **A secret to keep on the flash** (a code, a key): `deviceCrypto().seal()` and `unseal()` with a purpose name of
  its own. See `src/DeviceCrypto.h`.

A page needs no checks of its own: every request passes one function in `src/Portal.cpp`, which lets it through
only when the portal is unlocked for that browser and a posted form carries the session's token. Pages are written
piece by piece from flash, so none has to fit in memory.

Frame layouts follow [Paradox Alarm Interface](https://github.com/ParadoxAlarmInterface/pai).

## Changes in this fork

- Home Assistant MQTT discovery (alarm panel, zones in use, last arm/disarm), zone definitions read from the panel,
  `readzones` command, `hassio/ArmUser` topic.
- Security: the code of every command is checked by the panel (before, any code worked while a session was open),
  commands without a valid code never reach the panel, and the frame with the code is never sent twice; the MQTT
  password is no longer written to the panel's serial bus or shown in the portal; codes are never printed in
  trace output and are cleared from memory after use.
- Voltages in volts, and the battery and DC raw levels fixed (they were swapped).
- Reliable panel communication: checked frames with resync, events handled while waiting for a reply, no command
  sent while the panel is sending, timeouts instead of hangs, a larger receive buffer, retry for status reads,
  faster login, and fixed login and `setdate` frames.
- The MQTT broker set in the portal is used (it was ignored), and `setdate` handles daylight saving time.
- Fixed memory corruption on bypass and PGM commands and a buffer overflow when publishing.
- Code split into modules, with unit tests.
- Arduino core 4.0 (platform `espressif32` 9.0.0) and ArduinoJson 7. SSDP (UPnP discovery) is removed: nothing
  used it.
- A web portal of its own instead of WiFiManager: the same pages on the setup access point and on the network,
  locked with a portal password that is stored as an encrypted hash bound to the board, and made to take new
  settings and pages.
- The bridge keeps running while the MQTT broker can't be reached (before, it waited for the broker and did nothing
  else: no OTA update, no way to correct the broker's address).
- Encrypted MQTT (TLS) next to or instead of the unencrypted connection, each with its own server, port and login;
  the broker's certificate is always checked, against the public authorities or a certificate from the portal
  (self-signed, or your own authority's). MQTT user names and passwords are kept encrypted on the board. The
  Status page says why a broker isn't connected.
- A Zones page in the portal: each zone the panel uses can be switched off (no longer published, and removed from
  Home Assistant) and given a sensor kind, and each zone attribute can be switched off for all zones.
- The portal over HTTPS, next to or instead of HTTP (never neither), with a certificate the bridge makes itself
  or your own, for example from a certificate authority of your own. The certificate's key is kept encrypted on
  the board.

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
