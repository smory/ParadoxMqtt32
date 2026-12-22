# AGENTS.md

Instructions for AI agents working in this repo.

## Local files (optional, never committed)

Two files may exist in the repo root. Both are optional: either may be missing, and neither may ever be committed.

- `LOCAL-SETUP.md`: the user's own installation: board, wiring, power, panel model and firmware, network addresses and how to
  flash over the air. Read it when a task needs those details (flashing, testing on the device, hardware questions). Secrets for
  testing are not in it: see `~/.paradox-dev` under Security and privacy.
- `SESSION-NOTES.md`: notes on the work in progress: what is flashed, what was tested, findings and next steps. If it exists, read it
  before starting and update it after meaningful work.

If a file is missing, ask the user for the details you need instead of guessing.

## Project

ESP32 firmware (Arduino, PlatformIO) that talks to a Paradox alarm panel over its 9600 baud serial bus (37‑byte frames) and bridges
it to an MQTT broker, typically Home Assistant's. Fork of `maragelis/ParadoxMqtt32`.

- `src/main.cpp`: `setup()` and `loop()`.
- `src/main.h`: compile‑time config (`Hostname`, `TZ_INFO`, panel pins, timing constants, `PanelRxBufferSize`, `PANEL_DEBUG`).
- `src/PanelLink`: serial frames to and from the panel. `src/PanelCommands`: login, status, control and set date.
  `src/PanelEvents`: panel events published on MQTT. `src/ArmState`: arm state for Home Assistant and HomeKit.
- `src/Zones`: which zones the panel uses (zone definitions, cached in `/zones.json`). `src/ZoneConfig`: the
  settings of the portal's Zones page (`/zoneconfig.json`): which zones are broadcast, their sensor kinds, which
  attributes. `src/ZoneState`: each zone's state and label from the events, and the zone topics published from
  them. `src/Discovery`: Home Assistant discovery.
- `src/FlashFiles`: the file system on the flash: mounting it (never made new on a board that was set up) and
  saving a JSON file only when it is whole.
- `src/CommandHandler`: messages on the in topic. `src/BridgeUsers`: the bridge's users (`/users.json`), whose
  commands carry the one-time code of an authenticator app instead of a panel code, and the newest used time
  step (NVS). `src/UsersPage`: their portal page. `src/Mqtt`: the broker connections (unencrypted and over TLS,
  one or both) and publishing. `src/BrokerCertificate`: the certificates the encrypted broker's is checked against.
  `src/BridgeSettings`: the settings the portal shows and `/config.json` keeps (one table, in groups and pages;
  logins sealed).
  `src/Portal`: the web portal (lock, pages, forms; every request passes one gate). `src/PortalPages`: its own pages.
  `src/PortalAuth`: the portal password (`/portal.json`) and the lock. `src/DeviceCrypto`: keys bound to the board,
  for secrets kept on the flash. `src/WifiLink`: saved Wi‑Fi network, setup access point, search for networks.
  `src/NetworkSetup`: Wi‑Fi and MQTT start‑up, HTTP/mDNS, OTA. `src/Log`: trace output.
- `src/ParadoxEvents.cpp/.h`: event and sub‑event descriptions.
- `lib/ParadoxProtocol`: frame layouts, status parsing, labels and command parsing, with no Arduino dependencies.
  `lib/HassDiscovery`: Home Assistant discovery messages, also without Arduino dependencies.
  `lib/PortalCore`: the portal's lock, password rules and record, form fields, HTML and sealed text, also without
  Arduino dependencies. `lib/MqttCore`: the logic of the broker connections (retry times, messages that arrive
  twice, where a saved login may go, certificate dates, failure messages), also without Arduino dependencies.
  `lib/ZoneCore`: the zone settings and the learned zone labels with their file formats, also without Arduino
  dependencies. `lib/UserCore`: one-time codes (TOTP: SHA-1, HMAC, Base32), the users with their rights, sealed
  records and file format, and the check of a command's code (used codes, wrong codes, the lock), also without
  Arduino dependencies.
- `lib/Simple-Timer-Library-master`: vendored library.
- `platformio.ini`: the platform is pinned to an exact version (`espressif32@9.0.0`, Arduino core 4.0). Update it only on
  purpose, then check the core's changes that don't show as build errors (Arduino core 3 moved UART2's default pins, and
  `WiFi.setHostname()` only works before the interface exists). `partitions.csv` is the flash layout (1.875 MB app slots).
  Don't change it casually: OTA can't change a board's layout, so every board would need an erase and a USB flash.
- Project headers must not share a name with a header of the core or its libraries (core 3 and later have `Network.h`).

## Build and flash

```sh
pio run            # default firmware  -> .pio/build/esp32doit-devkit-v1/firmware.bin
pio run -e debug   # PANEL_DEBUG=1     -> .pio/build/debug/firmware.bin (raw frames on <Hostname>/status/raw)
```

Flash over USB with `pio run -t upload --upload-port <port>`, or over Wi‑Fi with `espota.py` (pass `-I <this computer's IP>`, otherwise
it reports "No response from device"; and `-a` with the update password once the board has one, written out as
`-a "$(tr -d '\n' < ~/.paradox-dev/.paradox-ota-password)"`, never printed). After an OTA update the board may take a few minutes to come back if its first Wi‑Fi join
fails.

```sh
pio test -e native # unit tests for the libraries in lib/, on this computer
```

Check changes by running the tests, building both envs and testing on the device. For the device there are helpers in
`scripts/device` (its `README.md`): a client for the portal, commands with a one-time code or the test panel code, and a
watcher for what the bridge answers. They take the addresses from `~/.paradox-dev/device.env` and print no secret. Tests use made‑up frames, codes and
keys only (see Security): the key in `test/test_users` is the RFCs' published test key.

## Security and privacy

- **Nothing that weakens the user's security goes into source files or the repo:** no alarm or user codes, passwords, IP or MAC
  addresses, zone or room names, room layout, panel serial or IDs, or captured frames with such data. Keep these in the local files
  above. Check diffs and commit messages for them before committing. Use placeholders in examples (`"password":"1234"`, `<broker-ip>`).
- **Secrets are optional:** the user may keep secrets made only for testing in the folder `~/.paradox-dev` (outside the repo), and
  may change or delete any of them at any time. If one is missing, ask; don't look for another one. What can be there:
  - `.paradox-mqtt`: the MQTT password.
  - `.paradox-brigde-portal-key`: the portal password.
  - `.paradox-ota-password`: the update password that the board asks for over Wi‑Fi (set on the portal's Updates page).
  - `.paradox-test-user-alarm-code`: the panel code of a separate alarm user created only for development. The user may remove
    that alarm user at any time.
  - `.paradox-test-user-name` and `.paradox-test-user-totp-secret`: the name and the authenticator key (Base32) of the bridge
    user for testing commands with a one-time code (the portal's Users page).
  - Not secrets, but of this installation and so kept there too: `device.env` (where the bridge and the broker are, for
    `scripts/device`), `broker-ca.pem` (what the broker's certificate is checked against) and `state/` (what those
    scripts keep between calls).
- Never read, print or log secrets. Pass them through the shell only (for example `-P "$PW"`, or a payload piped into `mosquitto_pub -s`).
  A one-time code computed from the test key is passed the same way, never printed.
  Never subscribe to `<Hostname>/in`: it echoes the code. Never ask for or use the user's own alarm code.
- The firmware must never expose a user code: debug output shows at most the first 4 bytes of a frame sent to the panel (the login
  frame carries the code in bytes 14–16).

## Working with the live panel

- Read‑only commands (`panelstatus` 0 and 1) may be sent without asking, with the test panel code or in the test user's
  name with a one-time code. Wrong one-time codes lock the test user for 3 hours after the fifth within an hour
  (the Users page ends the lock): count them.
- Arm, disarm, bypass, PGM and `setdate` only when the user asks, and arming or disarming only while the user is at home.
- Don't resend a control command automatically (bypass toggles). Don't retry a login after an error reply (keypad lockout).
- Flashing the device changes a live alarm bridge: say what will be flashed before doing it.

## Code conventions

- All writes to the panel go through `writePanelFrame()` (it waits for a quiet line). Replies are read with `readSerialQuick()`, which
  handles `Ex` event frames while it waits. `readFrame()` validates frames (checksum, resync).
- Debug‑only code goes behind `#if PANEL_DEBUG`. The default build must behave the same apart from the extra output.
- Keep timing values as named constants in `main.h`.
- New portal settings go into the table in `BridgeSettings.cpp`, new portal pages through `addPortalPage()` (see `Portal.h`).
  Pages never check the lock themselves and never register routes on the web server: `Portal.cpp` does both.
- Portal pages write HTML through `portal::HtmlWriter` (`text()` for anything that isn't fixed markup), with no inline
  styles or scripts. Logic that needs no board goes into `lib/PortalCore`, with tests.
- Secrets kept on the flash are sealed with `deviceCrypto()` (`DeviceCrypto.h`), each kind under its own purpose name.
  Never rename the NVS secret or a purpose: sealed data on the boards depends on them. A page never carries a saved secret.
  A new board secret is made only when NVS says that there is none (`loadBoardSecret()`), never because a read
  failed: a new one replaces the old one for good, with everything it sealed. The core's `Preferences` can't tell
  the two apart (`isKey()` and `getBytesLength()` say "nothing there" for every error), so NVS is asked directly.
  A setting that is a login is marked as sealed in the table, never written to `/config.json` as plain text.
- `saveSettings()` changes only the file. The settings in use stay as they were at the start until the bridge
  restarts, so a module never works with half old, half new settings: after a save, restart (`SavedRestart`).
- The zone settings are the exception to that: `saveZoneConfig()` writes them and uses them at once. After it,
  call `publishDiscovery()` and `publishZoneTopics()`. A zone that is switched off is published nowhere when it
  opens or closes: a new topic that carries zone states has to ask `zoneBroadcastEnabled()`, and one that
  carries a zone's label has to ask `zoneLabelsPublished()` (which events have a zone's label:
  `paradox::eventHasZoneLabel()`). The zone topics
  (`hassio/zoneN`, its attributes, `HomeKit/zoneN`) are published only in `ZoneState`; its `publishZoneTopics()`
  brings what the brokers retain of the zones in line, and also runs when a broker connects. With
  `usePartitions`, the partition in a zone's `hassio` topics is `zoneTopicPartition()` everywhere (discovery,
  events, the retained topics), not the partition an event names: a zone of both partitions has one topic.
- Everything published goes through `mqttPublish()` or `sendMQTT()` (`Mqtt.h`), which reach every connected broker:
  no module holds an MQTT client of its own. Connection tries happen only in the main loop, never inside a publish.
- `sendMQTT()` handles incoming MQTT traffic first, so a message can arrive inside any publish. Its handler must
  not talk to the panel there: in-topic messages are only queued (`handleInMessage()`), and the main loop runs
  them (`runPendingCommands()`). Don't use `inData` after something was published: take what is needed first.
- What a broker retains is published again when it connects (`onBrokerConnected()` in `main.cpp`: discovery, the
  zone topics, the arm state), because a publish while no broker is connected is lost.
- The encrypted connection always checks the broker's certificate and its name. Don't add a way around that
  (`setInsecure()`, an "ignore certificate errors" setting). A saved password is sent only to the broker it was
  saved for (`lib/MqttCore/MqttLogin.h`): a new setting that decides where a login goes belongs into that rule.
- Files that hold settings are written with `saveJsonFile()` (`FlashFiles.h`), which lets the new file take the
  old one's place only after reading it back whole: `written == measureJson()` proves nothing, because the
  core's file is a buffered stream and `close()` doesn't report a failed write. The file system is mounted
  only by `mountFlashFiles()`, never with "format when it fails" anywhere else. Code that reads a file which
  decides about access (the portal password, the users) asks `flashFilesAvailable()` first: a file system
  that didn't mount is not "nothing saved".
- Plain-text messages on the in topic (`name=value`) carry no code. Only what is harmless from anyone who can
  write the topic may be one: nothing that opens something (`ota=1`), takes the bridge off the network
  (`resetwifi=1`) or restarts it.
- `runPendingCommands()` handles a limited number of messages per call. Don't loop "until the queue is empty"
  anywhere: answering a message publishes, and publishing lets the next one in.
- A setting that guards something fails closed when it can't be read: an update password that doesn't open
  means no OTA updates, not updates without a password (`updatePasswordUnreadable()`).
- The users are a second exception to "restart after a save": `saveUsers()` writes them and uses them at once.
  A page that changes them works on a copy and hands it to `saveUsers()`, so they change whole or not at all.
- A user's panel code and authenticator key are sealed in one record (`lib/UserCore/UserStore.h`), together
  with the user's name and rights. They are opened only where a command of that user is checked
  (`Users::checkOtp()`) or the portal changes that user (`Users::open()`), and cleared right after. Nothing
  may give them back: no page, no topic, no trace line. The one exception is a key the bridge made itself,
  which the page that confirms the save shows once.
- A change to a user never keeps the saved panel code: the form has to bring the code, and that one is saved.
  Don't add a way to keep it "when the field is left empty" (whoever is in the portal could then give a user
  a key of their own and send commands with a code they never knew), and never compare a typed code with the
  saved one (the answer would let the saved code be guessed).
- A command with `user` gets its panel code from `checkUserOtp()` only, never from the message. A new command
  (`kCmd...`) needs its right in `usercore::permissionForCommand()`: until it has one, no user may run it.
  Answers to a wrong code and to a name that doesn't exist must stay the same.
- Never change what the boards have saved elsewhere either: the NVS entry that says the board had a file
  system (namespace `bridge`, key `had_files`), the sealing purpose `ota-password` and the setting's key
  `ota_password`.
- Never change what the boards have saved: the sealing purpose `panel-user`, the record's layout and version,
  the numbers of the rights (`kMay...`), the keys in `/users.json`, and the NVS entry of the newest used time
  step (namespace `users`, key `used_step`). A one-time code counts as used only once that step is written:
  keep the write before the command runs, and keep refusing the command when the write fails.
- Each commit must build on its own (`pio run` and `pio run -e debug`) and pass `pio test -e native`. One logical change per commit, message in the imperative.

## Git

- `master` is the main branch; `develop` is the integration branch; feature branches merge into `develop`.
- Do all new work in a feature branch (for example `fix/...`, `feature/...`), never directly on `develop` or `master`. If you are
  already on a feature branch and the new work is unrelated to that feature, ask the user whether to create a new feature branch.
- Commit or push only when the user asks. Never commit `LOCAL-SETUP.md` or `SESSION-NOTES.md`.
