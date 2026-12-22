# AGENTS.md

Instructions for AI agents working in this repo.

## Local files (optional, never committed)

Two files may exist in the repo root. Both are optional: either may be missing, and neither may ever be committed.

- `LOCAL-SETUP.md`: the user's own installation: board, wiring, power, panel model and firmware, network addresses, how to flash
  over the air, and where any test credentials live. Read it when a task needs those details (flashing, testing on the device, hardware questions).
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
- `src/CommandHandler`: messages on the in topic. `src/Mqtt`: the broker connections (unencrypted and over TLS,
  one or both) and publishing. `src/BrokerCertificate`: the certificates the encrypted broker's is checked against.
  `src/BridgeSettings`: the settings the portal shows and `/config.json` keeps (one table, in groups and pages;
  logins sealed).
  `src/Portal`: the web portal (lock, pages, forms; every request passes one gate). `src/PortalPages`: its own pages.
  `src/PortalAuth`: the portal password (`/portal.json`) and the lock. `src/PortalServers`: the web servers the
  portal answers on (HTTP, HTTPS or both, never neither). `src/SecureWebServer`: the core's web server over TLS.
  `src/TlsSession`: the server's side of a TLS connection, which never waits for the browser.
  `src/PortalCertificate`: the HTTPS certificate and its sealed key (`/portalcert.json`). `src/TlsIdentity`:
  certificates and keys read, checked, described and made. `src/DeviceCrypto`: keys bound to the board,
  for secrets kept on the flash. `src/WifiLink`: saved Wi‑Fi network, setup access point, search for networks.
  `src/NetworkSetup`: Wi‑Fi and MQTT start‑up, the web servers, mDNS, OTA. `src/Log`: trace output.
- `src/ParadoxEvents.cpp/.h`: event and sub‑event descriptions.
- `lib/ParadoxProtocol`: frame layouts, status parsing, labels and command parsing, with no Arduino dependencies.
  `lib/HassDiscovery`: Home Assistant discovery messages, also without Arduino dependencies.
  `lib/PortalCore`: the portal's lock, password rules and record, form fields, HTML, sealed text and the rules of
  how the portal is reached (`PortalAccess`), also without Arduino dependencies. `lib/MqttCore`: the logic of the broker connections (retry times, messages that arrive
  twice, where a saved login may go, certificate dates, failure messages), also without Arduino dependencies.
  `lib/ZoneCore`: the zone settings and the learned zone labels with their file formats, also without Arduino
  dependencies.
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
it reports "No response from device"). After an OTA update the board may take a few minutes to come back if its first Wi‑Fi join
fails.

```sh
pio test -e native # unit tests for the libraries in lib/, on this computer
```

Check changes by running the tests, building both envs and testing on the device. Tests use made‑up frames only (see Security).

## Security and privacy

- **Nothing that weakens the user's security goes into source files or the repo:** no alarm or user codes, passwords, IP or MAC
  addresses, zone or room names, room layout, panel serial or IDs, or captured frames with such data. Keep these in the local files
  above. Check diffs and commit messages for them before committing. Use placeholders in examples (`"password":"1234"`, `<broker-ip>`).
- **Secrets are optional:** the user may keep an MQTT password and a test alarm code in local files (see `LOCAL-SETUP.md`) and may
  delete them at any time. The alarm code belongs to a separate user created only for development, and the user may remove that alarm
  user at any time. If a secret is missing, ask; don't look for another one.
- Never read, print or log secrets. Pass them through the shell only (for example `-P "$PW"`, or a payload piped into `mosquitto_pub -s`).
  Never subscribe to `<Hostname>/in`: it echoes the code. Never ask for or use the user's own alarm code.
- The firmware must never expose a user code: debug output shows at most the first 4 bytes of a frame sent to the panel (the login
  frame carries the code in bytes 14–16).

## Working with the live panel

- Read‑only commands (`panelstatus` 0 and 1) may be sent without asking.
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
  A setting that is a login is marked as sealed in the table, never written to `/config.json` as plain text.
- The portal is on two web servers (HTTP and HTTPS), which take turns in the main loop. A page gets the request
  it works on (`PortalRequest`, with `encrypted()`) and keeps no web server of its own. The session of an unlock
  counts only for the way it was made (`portal::Session::accepts()`), and its cookie over HTTPS is marked so that
  browsers never send it over HTTP: keep both when the gate in `Portal.cpp` changes.
- The portal is never without a way in. Which servers run is decided in one place, `portal::resolveAccess()`
  (`lib/PortalCore/PortalAccess.h`), from the two switches, whether HTTPS can run, and the setup access point;
  what a form may save, in `portal::checkAccess()`: never both off, and HTTP off only from a form that came over
  HTTPS and leaves the certificate as it is (so HTTPS has worked, with that certificate, before it is the only
  way in). A new certificate comes into use with HTTP on: the Settings form saves the switches before the
  certificate, so that holds also when half of a save fails. Anything new that can switch a server off, or keep
  HTTPS from starting, goes through them. On the setup access point the portal is on HTTP only (phones open the
  setup page that way), and the Settings page is there too: that is the way back from an HTTPS that stopped
  working, so don't hide it there. An own certificate is taken only when a TLS server may use it
  (`TlsIdentity::read()`): with any other, every handshake fails and nothing tells the bridge.
- The portal answers only requests addressed to the bridge (`addressedToBridge()` in `Portal.cpp`): its host
  name, with and without `.local`, its addresses and the DNS names of its HTTPS certificate
  (`TlsIdentity::madeFor()`, `portal::hostMatchesName()`). Everything else is sent on to the bridge's address.
  Keep a name out of that list unless the bridge's owner gave it to the bridge: the check is what stops another
  site from reaching the portal through a visitor's browser.
- Nothing in `TlsSession` waits for a browser (only `write()` does, for a limited time): a handshake is a step
  per pass of the main loop. Keep it so, or a browser that says nothing stalls the panel's traffic. The private
  key of the HTTPS certificate is a secret: sealed under the purpose `portal-tls-key`, never on a page, never
  in a log or on MQTT. Don't use `mbedtls_pk_check_pair()` (in Mbed TLS 4.1.1 it refuses every RSA key in PKCS#8
  form): `TlsIdentity` compares the public keys. Mbed TLS's certificate and key structures are over a kilobyte
  each: not on the stack inside a request to the portal.
- `src/TlsSession.cpp` and `src/TlsIdentity.cpp` use nothing of the Arduino core, so they also build on the
  computer against Mbed TLS 4.1.1 and can be tried with `curl` and `openssl` before a flash (not part of
  `pio test`: see `SESSION-NOTES.md` for how, if it is there).
- `saveSettings()` changes only the file. The settings in use stay as they were at the start until the bridge
  restarts, so a module never works with half old, half new settings: after a save, restart (`SavedRestart`).
  The same goes for the HTTPS certificate (`PortalCertificate`).
- The zone settings are the exception to that: `saveZoneConfig()` writes them and uses them at once. After it,
  call `publishDiscovery()` and `publishZoneTopics()`. A zone that is switched off is published nowhere when it
  opens or closes: a new topic that carries zone states has to ask `zoneBroadcastEnabled()`, and one that
  carries a zone's label has to ask `zoneLabelsPublished()` (which events have a zone's label:
  `paradox::eventHasZoneLabel()`). The zone topics
  (`hassio/zoneN`, its attributes, `HomeKit/zoneN`) are published only in `ZoneState`; its `publishZoneTopics()`
  brings what the brokers retain of the zones in line, and also runs when a broker connects.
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
- Each commit must build on its own (`pio run` and `pio run -e debug`) and pass `pio test -e native`. One logical change per commit, message in the imperative.

## Git

- `master` is the main branch; `develop` is the integration branch; feature branches merge into `develop`.
- Do all new work in a feature branch (for example `fix/...`, `feature/...`), never directly on `develop` or `master`. If you are
  already on a feature branch and the new work is unrelated to that feature, ask the user whether to create a new feature branch.
- Commit or push only when the user asks. Never commit `LOCAL-SETUP.md` or `SESSION-NOTES.md`.
