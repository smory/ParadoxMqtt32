// Compile-time settings, shared by all source files.
#ifndef main_h
#define main_h

#include <Arduino.h>
#include <ArduinoJson.h>
#include <ParadoxCommand.h>
#include <ParadoxFrame.h>
#include <ParadoxStatus.h>
#include <ParadoxText.h>

// Bridge firmware version: the short git commit hash, set by scripts/git_version.py at build time
#ifndef FIRMWARE_VERSION
#define FIRMWARE_VERSION "unknown"
#endif
#define firmware FIRMWARE_VERSION

// Defaults for the MQTT brokers. The values saved from the portal (/config.json) replace them.
// All settings the portal shows are listed in BridgeSettings.cpp. The server is empty, so the setup asks for it.
#define mqtt_server       ""
#define mqtt_port         "1883"   // the usual port for MQTT without encryption
#define mqtt_user         ""
#define mqtt_password     ""
#define mqtt_tls_port     "8883"   // the usual port for MQTT over TLS
// Longest text of the certificates the encrypted broker's certificate is checked against (PEM). One certificate
// with a 2048-bit RSA key is about 1,300 bytes, with a 4096-bit key about 2,000, with an elliptic-curve key
// about 800. The bridge keeps the text in memory, and a portal form with it has to fit there too.
#define MqttCertificateMaxLength 4096

#define Hostname          "paradox32CTL" //not more than 15

// Setup access point (see NetworkSetup.h): <Hostname> with this password, the portal at http://192.168.4.1.
// With a saved Wi-Fi network, the board restarts and tries that network again when the portal isn't used for
// PortalTimeoutSeconds.
#define AccessPointPassword "configParadox32"
#define PortalTimeoutSeconds 180
// How long the board tries to join the saved Wi-Fi network at start before it becomes the setup access point
#define WifiJoinTimeoutSeconds 30
// While Wi-Fi is down in normal operation: how often the board starts joining again by itself
#define WifiRejoinMs 15000

// The portal's lock (see Portal.h and PortalAuth.h). The portal password itself is set in the portal.
#define PortalUnlockSeconds 300        // the portal locks when it isn't used for this long
#define PortalUnlockMaxSeconds 1800    // ...and this long after unlocking at the latest
#define PortalFreeAttempts 5           // wrong passwords before the next try has to wait
#define PortalFirstWaitSeconds 30      // the wait after that; it doubles with every further wrong password
#define PortalMaxWaitSeconds 900       // ...up to this
// A portal password is stored as a slow hash (PBKDF2-HMAC-SHA256). The number of rounds is what the board does in
// PasswordHashMs, but never fewer than PasswordHashMinRounds. An ESP32 does about 4,300 rounds a second, so there
// the lower limit applies and one hash takes about 1.2 s. Checking a password takes that long too, and the bridge
// handles nothing else meanwhile (the panel's bytes wait in the receive buffer, see PanelRxBufferSize).
#define PasswordHashMs 250
#define PasswordHashMinRounds 5000
#define PasswordHashMaxRounds 200000

// The portal's two ways in (see PortalServers.h): HTTP and HTTPS. Which of them are on is set in the portal.
// The ports are the ones browsers assume: the addresses the portal sends browsers to carry no port.
#define PortalHttpPort 80
#define PortalHttpsPort 443
// A browser that starts an HTTPS connection has this long to finish the TLS handshake. The bridge goes on with
// its other work while it waits for the browser; only the handshake's own arithmetic holds it up (about half a
// second with an elliptic-curve key, more with an RSA key).
#define PortalTlsHandshakeTimeoutMs 8000
// ...and this long to take a piece of a page that the bridge sends. While the bridge waits for that, it looks
// every PortalTlsWaitSliceMs whether the browser has taken some.
#define PortalTlsWriteTimeoutMs 5000
#define PortalTlsWaitSliceMs 50
// TLS sessions the bridge remembers, so that a browser's next connections (a page's style sheet, the next
// page) need no full handshake again
#define PortalTlsSessions 6
// A certificate the bridge makes itself is valid this long. Not longer: Apple's browsers refuse server
// certificates that are valid for more than 825 days, also ones the user trusts by hand.
#define PortalCertificateDays 825
// The Status page warns when the portal's certificate runs out within this many days
#define PortalCertificateWarnDays 30
// Longest text of an own certificate for the portal (PEM), with the certificates of the authorities that signed
// it, and of its private key (an RSA key of 3072 bits is about 2,500 bytes). A portal form with both has to fit
// in memory.
#define PortalCertificateMaxLength 4096
#define PortalKeyMaxLength 2600

// MQTT connection tries while a broker can't be reached. A try blocks the bridge for seconds (the panel's bytes
// wait in the receive buffer meanwhile), so a connection that keeps failing is tried less often. The times count
// from the end of a try.
#define MqttRetryMs 5000          // between the first tries
#define MqttFastRetries 3         // after this many failures in a row...
#define MqttSlowRetryMs 15000     // ...this long between tries
#define MqttSlowRetries 10        // and after this many...
#define MqttSlowestRetryMs 60000  // ...this long
// What a try waits for at most. Not counted: looking up a server's name, which has no limit here (an IP
// address as the server avoids it), and a broker that sends its answer byte by byte.
#define MqttConnectTimeoutMs 3000          // the server accepting the connection
#define MqttTlsHandshakeTimeoutSeconds 6   // the TLS handshake (about 2 s on an ESP32 with a 2048-bit RSA key)
#define MqttReplyTimeoutSeconds 5          // each part of the broker's answer to the MQTT login
// MQTT keep-alive: after this long without traffic the bridge sends a ping, and the broker gives the bridge up
// (and publishes LWT OFF) after one and a half times as long without any. With both connections on, a try for
// the one that is down keeps the bridge from pinging the other: there the time is longer, so that the broker
// waits 30 s past a due ping, more than a try takes.
#define MqttKeepAliveSeconds 15
#define MqttKeepAliveBothSeconds 60
// With both connections leading to the same broker, every message on the in topic arrives twice. A copy that
// arrives over the other connection within this time is dropped, so a command runs once (see lib/MqttCore).
// Longer than a command takes: the copy may wait in its connection until the command is done.
#define MqttDuplicateWindowMs 10000
// The Status page warns when the certificates in the settings expire within this many days, and the status topic
// gets a message about it once a day.
#define MqttCertificateWarnDays 30
// The clock counts from 1970 until the network time arrives: an earlier time than this means "not set yet".
#define ClockSetAfter 1700000000

// Local time zone for the setdate command, as a POSIX TZ string, so daylight saving time is handled.
// Central Europe: "CET-1CEST,M3.5.0,M10.5.0/3". UK: "GMT0BST,M3.5.0/1,M10.5.0". US Eastern: "EST5EDT,M3.2.0,M11.1.0".
#define TZ_INFO "CET-1CEST,M3.5.0,M10.5.0/3"
const char* const ntpServer = "pool.ntp.org";

#define MessageLength paradox::kFrameLength

// Panel serial port (UART2) pins: the ESP32 DevKit's RX2 and TX2. Always passed to begin(): Arduino core 3 and
// later default UART2 to GPIO4 and GPIO25 instead.
#define PanelRxPin 16
#define PanelTxPin 17

// Receive buffer for the panel serial port. 1024 bytes hold about 1 s of panel data at 9600 baud
// (960 bytes/s), so short Wi-Fi or MQTT stalls in the main loop don't drop panel bytes. Core default: 256.
#define PanelRxBufferSize 1024

// Command timing, in milliseconds. A 15-minute test showed that a command the panel gets while it is
// sending an event (one frame takes about 39 ms at 9600 baud) is often ignored or its reply is mangled.
#define PanelQuietMs 50                  // before sending, wait until the panel has sent nothing for this long
#define PanelQuietMaxWaitMs 500          // ...but send anyway after waiting this long
#define PanelReplyTimeoutMs 1000         // reply to login or status (normally about 80 ms); one retry after that
#define PanelControlReplyTimeoutMs 2000  // reply to arm, disarm, bypass, PGM or setdate; never retried
// After a login the panel sends a "Software log on" event (about 115 ms after the login reply), but not when
// its session was still open. Wait for it at most this long, so the next command doesn't collide with it.
#define PanelLogOnEventTimeoutMs 500

// Result of waiting for a reply from the panel
enum PanelReply { ReplyOk, ReplyError, ReplyTimeout };

#define LED LED_BUILTIN

const bool USE6DigitCode = false;

const bool Hassio = 1;          // 1 enables 0 disables Hassio-Openhab support
const bool HomeKit = 1;         // enables homekit topic
const bool SendAllE0events = 1; // If you need all events set to 1 else 0
const bool usePartitions = 0;   // If you use partitions enable this to get partition number in Hassio topic

const int ArmStateRefresh = 0;  // will send arm state every 30 seconds dont use smaller then 30, 0 to disable;

// Panel serial debugging, off by default. When 1:
// - every 37-byte frame from the panel is published as hex to <Hostname>/status/raw
//   (labels: "quick" = reply to a command, "loop" = unsolicited frame, "quick-timeout" = no reply)
// - "baud=<rate>" on the in topic changes the panel serial speed until the next restart
// Build with it on: pio run -e debug   (env in platformio.ini)
#ifndef PANEL_DEBUG
#define PANEL_DEBUG 0
#endif

#define def_topicOut "out"
#define def_topicStatus "status"
#define def_topicIn "in"
#define def_topicHassioArm "hassio/Arm"
#define def_topicHassio "hassio"
#define def_topicArmHomekit "HomeKit"
// Who armed or disarmed, as JSON (not retained, so the user's name isn't stored on the broker):
// {"text":"Disarmed by <user>","action":"disarmed","user":7,"label":"<user>","partition":0,"time":"..."}
#define def_topicArmUser "hassio/ArmUser"

// Home Assistant MQTT discovery (needs Hassio): the bridge announces the alarm panel and the zones in use, so
// Home Assistant creates the entities by itself. The broker user needs write access to
// <prefix>/+/<Hostname>/# and read access to <prefix>/status.
const bool UseHassDiscovery = 1;
#define HassDiscoveryPrefix "homeassistant"

// MQTT packet buffer (PubSubClient's default is 256 bytes, too small for discovery messages)
#define MqttBufferSize 1536

// Messages on the in topic wait in a queue until the main loop runs them, in order: at once when the bridge is
// idle, after the running command otherwise.
// A command is about 60 bytes. Longer messages than InMessageMaxLength (the JSON parser reads no more anyway) and
// messages beyond a full queue are dropped; the status topic reports them once the running command is done.
#define InQueueLength 4
#define InMessageMaxLength 256

// Settings that commands on the in topic can change at runtime (defined in main.cpp):
// trace=1/0 (trace output on the USB serial port, default off), ota=1/0 (default on), and
// sendeventdescriptions=1/0 (event descriptions in the out messages, default on; they can slow down
// busy systems).
extern bool TRACE;
extern bool OTAUpdate;
extern bool SendEventDescriptions;

enum SecuritySystemCurrentStates
{
    STAY_ARM=0,AWAY_ARM = 1,NIGHT_ARM = 2,DISARMED = 3,ALARM_TRIGGERED = 4
};

enum SecuritySystemStates
{
    SecuritySystemTargetState=0,SecuritySystemCurrentState=1
};

#endif /*main_h*/
