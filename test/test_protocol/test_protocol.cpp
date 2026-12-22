// Tests for lib/ParadoxProtocol. They run on the computer: pio test -e native
// Only made-up frames here: no real panel IDs, labels or codes.
#include <ParadoxCommand.h>
#include <ParadoxFrame.h>
#include <ParadoxPanel.h>
#include <ParadoxStatus.h>
#include <ParadoxText.h>
#include <ParadoxZones.h>
#include <string.h>
#include <unity.h>

using namespace paradox;

void setUp() {}
void tearDown() {}

// A frame with the given leading bytes, zeros elsewhere and a correct checksum.
static void makeFrame(uint8_t* frame, const uint8_t* head, int headLength) {
  memset(frame, 0, kFrameLength);
  memcpy(frame, head, headLength);
  frame[kFrameLength - 1] = frameChecksum(frame);
}

static void test_start_frame() {
  uint8_t f[kFrameLength];
  buildStartCommunication(f);
  TEST_ASSERT_EQUAL_HEX8(0x5F, f[0]);
  TEST_ASSERT_EQUAL_HEX8(0x20, f[1]);
  TEST_ASSERT_EQUAL_HEX8(0x05, f[33]);
  TEST_ASSERT_EQUAL_HEX8(0x84, f[36]);  // the loopback test showed "5F 20 00 ... 05 00 00 84"
}

static void test_memory_read_frames() {
  uint8_t f[kFrameLength];
  buildMemoryRead(f, kRamStatusBase + 0);
  const uint8_t status0[] = {0x50, 0x00, 0x80, 0x00};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(status0, f, 4);
  TEST_ASSERT_EQUAL_HEX8(0x05, f[33]);
  TEST_ASSERT_EQUAL_HEX8(0xD5, f[36]);

  buildMemoryRead(f, kRamStatusBase + 1);
  TEST_ASSERT_EQUAL_HEX8(0x01, f[3]);
  TEST_ASSERT_EQUAL_HEX8(0xD6, f[36]);

  buildMemoryRead(f, 0x0730);
  TEST_ASSERT_EQUAL_HEX8(0x07, f[2]);
  TEST_ASSERT_EQUAL_HEX8(0x30, f[3]);
  TEST_ASSERT_EQUAL_HEX8(0x8C, f[36]);
}

static void test_control_and_setdate_frames() {
  uint8_t f[kFrameLength];
  buildControl(f, kCmdDisarm, 1);
  TEST_ASSERT_EQUAL_HEX8(0x40, f[0]);
  TEST_ASSERT_EQUAL_HEX8(0x05, f[2]);
  TEST_ASSERT_EQUAL_HEX8(0x01, f[3]);
  TEST_ASSERT_EQUAL_HEX8(0x4B, f[36]);

  buildSetDate(f, 2026, 12, 19, 13, 36);
  const uint8_t date[] = {0x30, 0, 0, 0, 20, 26, 12, 19, 13, 36};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(date, f, 10);
  TEST_ASSERT_EQUAL_HEX8(0xB3, f[36]);
}

static void test_set_date_delay() {
  TEST_ASSERT_EQUAL_UINT32(0, setDateDelayMs(0, 0));            // a minute just started
  TEST_ASSERT_EQUAL_UINT32(0, setDateDelayMs(0, 499));          // still close enough
  TEST_ASSERT_EQUAL_UINT32(59500, setDateDelayMs(0, 500));
  TEST_ASSERT_EQUAL_UINT32(7000, setDateDelayMs(53, 0));        // 10:56:53 -> wait for 10:57:00
  TEST_ASSERT_EQUAL_UINT32(30000, setDateDelayMs(30, 0));
  TEST_ASSERT_EQUAL_UINT32(1, setDateDelayMs(59, 999));
  TEST_ASSERT_EQUAL_UINT32(52750, setDateDelayMs(1766227147, 250));  // seconds since the epoch work too (:07.25)
}

static void test_code_fingerprint() {
  UserCode a = parseUserCode("1234", false);
  UserCode b = parseUserCode("1235", false);
  TEST_ASSERT_EQUAL_UINT32(codeFingerprint(a, 42), codeFingerprint(a, 42));
  TEST_ASSERT_NOT_EQUAL(codeFingerprint(a, 42), codeFingerprint(b, 42));
  TEST_ASSERT_NOT_EQUAL(codeFingerprint(a, 42), codeFingerprint(a, 43));
}

static void test_login_frame() {
  uint8_t reply[kFrameLength];
  const uint8_t head[] = {0x00, 0, 0, 0, 0x41, 0x04, 0x92, 0x04, 0x12, 0x34};
  makeFrame(reply, head, sizeof(head));

  UserCode code = parseUserCode("1234", false);
  uint8_t f[kFrameLength];
  buildLogin(f, reply, code, false);
  TEST_ASSERT_EQUAL_HEX8(0x00, f[0]);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(head + 4, f + 4, 6);
  TEST_ASSERT_EQUAL_HEX8(0x00, f[10]);  // PC password 0000
  TEST_ASSERT_EQUAL_HEX8(0x00, f[11]);
  TEST_ASSERT_EQUAL_HEX8(0x55, f[13]);
  TEST_ASSERT_EQUAL_HEX8(0x12, f[14]);
  TEST_ASSERT_EQUAL_HEX8(0x34, f[15]);
  TEST_ASSERT_EQUAL_HEX8(0x00, f[16]);
  TEST_ASSERT_EQUAL_HEX8(0x05, f[33]);
  TEST_ASSERT_EQUAL_HEX8(frameChecksum(f), f[36]);

  buildLogin(f, reply, parseUserCode("123456", true), true);
  TEST_ASSERT_EQUAL_HEX8(0x56, f[16]);
}

static void test_frame_validation() {
  uint8_t f[kFrameLength];
  const uint8_t event[] = {0xE0, 0x14, 0x1A, 0x0C, 0x13, 0x0D, 0x24, 0x01, 0x03};
  makeFrame(f, event, sizeof(event));
  TEST_ASSERT_TRUE(isValidFrame(f));

  f[36] ^= 1;  // wrong checksum
  TEST_ASSERT_FALSE(isValidFrame(f));

  memset(f, 0, kFrameLength);  // all zeros has a correct checksum, but isn't a frame
  TEST_ASSERT_FALSE(isValidFrame(f));

  const uint8_t unknownType[] = {0x20, 0x01};
  makeFrame(f, unknownType, sizeof(unknownType));
  TEST_ASSERT_FALSE(isValidFrame(f));
}

static void test_label_to_utf8() {
  char out[kLabelUtf8Size];
  const uint8_t plain[16] = {'Z', 'o', 'n', 'e', ' ', 'A', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' '};
  TEST_ASSERT_EQUAL(6, labelToUtf8(plain, 16, out, sizeof(out)));
  TEST_ASSERT_EQUAL_STRING("Zone A", out);

  const uint8_t accented[16] = {' ', ' ', 'c', 'a', 'f', 0x96, 0x01, ' '};
  labelToUtf8(accented, 16, out, sizeof(out));
  TEST_ASSERT_EQUAL_STRING("caf\xC3\xA9", out);  // café; leading, trailing and control characters dropped

  char small[4];
  labelToUtf8(plain, 16, small, sizeof(small));
  TEST_ASSERT_EQUAL_STRING("Zon", small);
}

static void test_user_code() {
  UserCode c = parseUserCode("1234", false);
  TEST_ASSERT_EQUAL_HEX8(0x12, c.bytes[0]);
  TEST_ASSERT_EQUAL_HEX8(0x34, c.bytes[1]);
  TEST_ASSERT_EQUAL_HEX8(0xFF, c.bytes[2]);

  c = parseUserCode("0000", false);  // a pair below 10 gets 0xA0 added
  TEST_ASSERT_EQUAL_HEX8(0xA0, c.bytes[0]);
  TEST_ASSERT_EQUAL_HEX8(0xA0, c.bytes[1]);

  c = parseUserCode("0512", false);
  TEST_ASSERT_EQUAL_HEX8(0xA5, c.bytes[0]);
  TEST_ASSERT_EQUAL_HEX8(0x12, c.bytes[1]);

  c = parseUserCode("12", false);  // a missing pair counts as 0
  TEST_ASSERT_EQUAL_HEX8(0xA0, c.bytes[1]);

  c = parseUserCode("123456", true);
  TEST_ASSERT_EQUAL_HEX8(0x56, c.bytes[2]);
}

static void test_user_code_validation() {
  TEST_ASSERT_TRUE(isValidUserCode("1234", false));
  TEST_ASSERT_TRUE(isValidUserCode("0000", false));
  TEST_ASSERT_TRUE(isValidUserCode("123456", true));
  TEST_ASSERT_FALSE(isValidUserCode("", false));
  TEST_ASSERT_FALSE(isValidUserCode("null", false));     // what a missing "password" becomes
  TEST_ASSERT_FALSE(isValidUserCode("123", false));
  TEST_ASSERT_FALSE(isValidUserCode("12345", false));
  TEST_ASSERT_FALSE(isValidUserCode("123456", false));   // would be cut to its first 4 digits
  TEST_ASSERT_FALSE(isValidUserCode("1234", true));      // the third byte would be made up
  TEST_ASSERT_FALSE(isValidUserCode("12a4", false));
  TEST_ASSERT_FALSE(isValidUserCode(" 1234", false));
  TEST_ASSERT_FALSE(isValidUserCode("-123", false));
}

static void test_wipe_memory() {
  char code[] = "1234";
  wipeMemory(code, sizeof(code));
  for (size_t i = 0; i < sizeof(code); i++) {
    TEST_ASSERT_EQUAL_HEX8(0, code[i]);
  }
}

static void test_command_names_and_subcommands() {
  TEST_ASSERT_EQUAL_HEX8(kCmdFullArm, commandFromName("ARM"));
  TEST_ASSERT_EQUAL_HEX8(kCmdDisarm, commandFromName("Disarm"));
  TEST_ASSERT_EQUAL_HEX8(kCmdDisarm, commandFromName("3"));
  TEST_ASSERT_EQUAL_HEX8(kCmdStayArm, commandFromName("stay"));
  TEST_ASSERT_EQUAL_HEX8(kCmdSleepArm, commandFromName("sleep"));
  TEST_ASSERT_EQUAL_HEX8(kCmdBypass, commandFromName("10"));
  TEST_ASSERT_EQUAL_HEX8(kCmdPgmOn, commandFromName("PGM_ON"));
  TEST_ASSERT_EQUAL_HEX8(kCmdPgmOff, commandFromName("pgmoff"));
  TEST_ASSERT_EQUAL_HEX8(kCmdPanelStatus, commandFromName("PanelStatus"));
  TEST_ASSERT_EQUAL_HEX8(kCmdSetDate, commandFromName("setdate"));
  TEST_ASSERT_EQUAL_HEX8(kCmdArmState, commandFromName("armstate"));
  TEST_ASSERT_EQUAL_HEX8(kCmdReadZones, commandFromName("ReadZones"));
  TEST_ASSERT_EQUAL_HEX8(kCmdNone, commandFromName("arming"));
  TEST_ASSERT_EQUAL_HEX8(kCmdNone, commandFromName(""));

  TEST_ASSERT_EQUAL(0, parseSubcommand("0"));
  TEST_ASSERT_EQUAL(31, parseSubcommand("31"));
  TEST_ASSERT_EQUAL(1, parseSubcommand("0x1F"));  // only 3 characters are read
  TEST_ASSERT_EQUAL(8, parseSubcommand("010"));   // a leading 0 means octal
  TEST_ASSERT_EQUAL(0, parseSubcommand("abc"));
}

static void test_command_json() {
  Command c;
  char json1[] = "{\"password\":\"1234\",\"Command\":\"disarm\",\"Subcommand\":\"1\"}";
  TEST_ASSERT_TRUE(parseCommandJson(json1, strlen(json1), false, c));
  TEST_ASSERT_EQUAL_HEX8(0x12, c.code.bytes[0]);
  TEST_ASSERT_EQUAL_HEX8(0x34, c.code.bytes[1]);
  TEST_ASSERT_TRUE(c.codeValid);
  TEST_ASSERT_EQUAL_HEX8(kCmdDisarm, c.command);
  TEST_ASSERT_EQUAL(1, c.subcommand);

  char json2[] = "{\"password\":\"1234\",\"Command\":\"arm\",\"SecuritySystemTargetState\":3,\"Subcommand\":1}";
  TEST_ASSERT_TRUE(parseCommandJson(json2, strlen(json2), false, c));
  TEST_ASSERT_EQUAL_HEX8(kCmdDisarm, c.command);  // HomeKit state wins
  TEST_ASSERT_EQUAL(1, c.subcommand);

  char json3[] = "{\"Command\":\"panelstatus\"}";
  TEST_ASSERT_TRUE(parseCommandJson(json3, strlen(json3), false, c));
  TEST_ASSERT_EQUAL_HEX8(kCmdPanelStatus, c.command);
  TEST_ASSERT_EQUAL(0, c.subcommand);
  TEST_ASSERT_EQUAL_HEX8(0xA0, c.code.bytes[0]);  // no password
  TEST_ASSERT_FALSE(c.codeValid);                 // ...so it must not go to the panel

  char jsonNumber[] = "{\"password\":1234,\"Command\":\"arm\"}";  // a number works as before
  TEST_ASSERT_TRUE(parseCommandJson(jsonNumber, strlen(jsonNumber), false, c));
  TEST_ASSERT_TRUE(c.codeValid);
  TEST_ASSERT_EQUAL_HEX8(0x12, c.code.bytes[0]);

  char jsonShort[] = "{\"password\":\"123\",\"Command\":\"arm\"}";
  TEST_ASSERT_TRUE(parseCommandJson(jsonShort, strlen(jsonShort), false, c));
  TEST_ASSERT_FALSE(c.codeValid);
  TEST_ASSERT_EQUAL_HEX8(kCmdFullArm, c.command);

  // A key with a null value still counts: here the HomeKit state (null) wins over "Command"
  char json4[] = "{\"Command\":\"arm\",\"SecuritySystemTargetState\":null}";
  TEST_ASSERT_TRUE(parseCommandJson(json4, strlen(json4), false, c));
  TEST_ASSERT_EQUAL_HEX8(kCmdNone, c.command);

  // The payload isn't changed
  char json5[] = "{\"password\":\"1234\",\"Command\":\"arm\"}";
  char copy[sizeof(json5)];
  memcpy(copy, json5, sizeof(json5));
  TEST_ASSERT_TRUE(parseCommandJson(json5, strlen(json5), false, c));
  TEST_ASSERT_EQUAL_STRING(copy, json5);
  TEST_ASSERT_EQUAL_HEX8(kCmdFullArm, c.command);

  char bad[] = "{\"password\":";
  TEST_ASSERT_FALSE(parseCommandJson(bad, strlen(bad), false, c));
}

static Command parsed(const char* json) {
  Command c;
  memset(&c, 0x55, sizeof(c));  // nothing is left as it was
  TEST_ASSERT_TRUE_MESSAGE(parseCommandJson(json, strlen(json), false, c), json);
  return c;
}

static void test_command_json_of_a_user() {
  // A command of a bridge user: the name in lower case, the one-time code as its six digits
  Command c = parsed("{\"user\":\"Anna\",\"otp\":\"012345\",\"Command\":\"arm\",\"Subcommand\":\"1\"}");
  TEST_ASSERT_TRUE(c.byUser);
  TEST_ASSERT_EQUAL_STRING("anna", c.user);
  TEST_ASSERT_EQUAL_STRING("012345", c.otp);
  TEST_ASSERT_EQUAL_HEX8(kCmdFullArm, c.command);
  TEST_ASSERT_EQUAL(1, c.subcommand);
  TEST_ASSERT_FALSE(c.codeValid);  // it carries no panel code

  // The code as a number has lost its leading zeros: they are put back
  c = parsed("{\"user\":\"anna\",\"otp\":12345,\"Command\":\"disarm\"}");
  TEST_ASSERT_EQUAL_STRING("012345", c.otp);
  c = parsed("{\"user\":\"anna\",\"otp\":0,\"Command\":\"disarm\"}");
  TEST_ASSERT_EQUAL_STRING("000000", c.otp);
  c = parsed("{\"user\":\"anna\",\"otp\":999999,\"Command\":\"disarm\"}");
  TEST_ASSERT_EQUAL_STRING("999999", c.otp);

  // What isn't a code is no code
  const char* const badCodes[] = {
      "{\"user\":\"anna\",\"otp\":\"12345\"}",   "{\"user\":\"anna\",\"otp\":\"1234567\"}",
      "{\"user\":\"anna\",\"otp\":\"12345a\"}",  "{\"user\":\"anna\",\"otp\":\" 12345\"}",
      "{\"user\":\"anna\",\"otp\":1000000}",     "{\"user\":\"anna\",\"otp\":-12345}",
      "{\"user\":\"anna\",\"otp\":1234.5}",      "{\"user\":\"anna\",\"otp\":true}",
      "{\"user\":\"anna\",\"otp\":null}",        "{\"user\":\"anna\",\"otp\":[1,2,3,4,5,6]}",
      "{\"user\":\"anna\"}",
  };
  for (const char* json : badCodes) {
    c = parsed(json);
    TEST_ASSERT_TRUE_MESSAGE(c.byUser, json);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("", c.otp, json);
  }

  // A "password" next to "user" isn't read: no code from the message can reach the panel
  c = parsed("{\"user\":\"anna\",\"password\":\"1234\",\"otp\":\"123456\",\"Command\":\"arm\"}");
  TEST_ASSERT_TRUE(c.byUser);
  TEST_ASSERT_FALSE(c.codeValid);
  TEST_ASSERT_EQUAL_HEX8(0xA0, c.code.bytes[0]);  // as without a password
  TEST_ASSERT_EQUAL_HEX8(0xA0, c.code.bytes[1]);

  // A name that isn't one is nobody's, but the command stays a user's command (it never falls back to the
  // password). A name that is too long isn't cut short: its first 16 characters could be someone.
  const char* const badNames[] = {
      "{\"user\":\"abcdefghijklmnopq\",\"password\":\"1234\",\"otp\":\"123456\"}",
      "{\"user\":\"\",\"password\":\"1234\",\"otp\":\"123456\"}",
      "{\"user\":7,\"password\":\"1234\",\"otp\":\"123456\"}",
      "{\"user\":null,\"password\":\"1234\",\"otp\":\"123456\"}",
      "{\"user\":[\"anna\"],\"password\":\"1234\",\"otp\":\"123456\"}",
  };
  for (const char* json : badNames) {
    c = parsed(json);
    TEST_ASSERT_TRUE_MESSAGE(c.byUser, json);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("", c.user, json);
    TEST_ASSERT_FALSE_MESSAGE(c.codeValid, json);
  }
  c = parsed("{\"user\":\"abcdefghijklmnop\",\"otp\":\"123456\"}");  // 16 characters
  TEST_ASSERT_EQUAL_STRING("abcdefghijklmnop", c.user);

  // A command with a panel code is no user's command, with or without an "otp"
  c = parsed("{\"password\":\"1234\",\"Command\":\"arm\"}");
  TEST_ASSERT_FALSE(c.byUser);
  TEST_ASSERT_EQUAL_STRING("", c.user);
  TEST_ASSERT_EQUAL_STRING("", c.otp);
  TEST_ASSERT_TRUE(c.codeValid);
  c = parsed("{\"password\":\"1234\",\"otp\":\"123456\",\"Command\":\"arm\"}");
  TEST_ASSERT_FALSE(c.byUser);
  TEST_ASSERT_TRUE(c.codeValid);
}

static void test_status_blocks() {
  uint8_t f[kFrameLength] = {0x51, 0x00, 0x80, 0x00};
  f[4] = 0x82;
  f[6] = 0x03;
  f[8] = 0x01;
  f[15] = 207;
  f[16] = 152;
  f[17] = 148;
  f[19] = 0x04;
  f[22] = 0x80;
  SystemStatus s;
  parseStatusBlock0(f, s);
  TEST_ASSERT_TRUE(s.timerLoss);
  TEST_ASSERT_TRUE(s.powerTrouble);
  TEST_ASSERT_TRUE(s.acFailure);
  TEST_ASSERT_TRUE(s.batteryTrouble);
  TEST_ASSERT_TRUE(s.telephoneLine);
  TEST_ASSERT_EQUAL(207, s.inputLevel);
  TEST_ASSERT_EQUAL(152, s.batteryLevel);
  TEST_ASSERT_EQUAL(148, s.dcLevel);
  TEST_ASSERT_FALSE(s.zoneOpen[0]);
  TEST_ASSERT_TRUE(s.zoneOpen[2]);   // zone 3
  TEST_ASSERT_TRUE(s.zoneOpen[31]);  // zone 32

  uint8_t g[kFrameLength] = {0x51, 0x00, 0x80, 0x01};
  g[17] = 0x15;
  g[18] = 0x08;
  g[21] = 0x02;
  PartitionStatus p[2];
  parseStatusBlock1(g, p);
  TEST_ASSERT_TRUE(p[0].alarm);
  TEST_ASSERT_TRUE(p[0].stay);
  TEST_ASSERT_TRUE(p[0].arm);
  TEST_ASSERT_FALSE(p[0].sleep);
  TEST_ASSERT_TRUE(p[0].zoneBypassed);
  TEST_ASSERT_TRUE(p[1].sleep);
  TEST_ASSERT_FALSE(p[1].arm);
  TEST_ASSERT_FALSE(p[1].zoneBypassed);
}

static void test_voltages() {
  TEST_ASSERT_EQUAL(167, inputVoltageTenths(207));  // 16.7 V
  TEST_ASSERT_EQUAL(14, inputVoltageTenths(0));     // 1.4 V
  TEST_ASSERT_EQUAL(203, inputVoltageTenths(255));  // 20.3 V
  TEST_ASSERT_EQUAL(136, dcVoltageTenths(152));     // 13.6 V
  TEST_ASSERT_EQUAL(132, dcVoltageTenths(148));     // 13.2 V
  TEST_ASSERT_EQUAL(0, dcVoltageTenths(0));
  TEST_ASSERT_EQUAL(228, dcVoltageTenths(255));     // 22.8 V
}

static void test_panel_info() {
  uint8_t f[kFrameLength];
  const uint8_t head[] = {0x00, 0, 0, 0, 0x41, 0x04, 0x92, 0x04, 0x12, 0x34};
  makeFrame(f, head, sizeof(head));
  PanelInfo info;
  parseStartReply(f, info);
  TEST_ASSERT_EQUAL(65, info.productId);
  TEST_ASSERT_EQUAL_STRING("MG5050", panelModelName(info.productId));
  char text[24];
  formatPanelFirmware(info, text, sizeof(text));
  TEST_ASSERT_EQUAL_STRING("4.92 (build 4)", text);

  TEST_ASSERT_EQUAL_STRING("SP6000", panelModelName(22));
  TEST_ASSERT_NULL(panelModelName(99));
}

static void test_zone_definitions() {
  TEST_ASSERT_EQUAL(3, kZoneDefinitionReads);
  TEST_ASSERT_EQUAL_HEX16(0x0730, zoneDefinitionReadAddress(0));
  TEST_ASSERT_EQUAL_HEX16(0x0750, zoneDefinitionReadAddress(1));
  TEST_ASSERT_EQUAL_HEX16(0x0770, zoneDefinitionReadAddress(2));

  uint8_t data[kZoneDefinitionReads * kMemoryReadSize] = {0};
  const uint8_t zone1[] = {1, 0, 0x40};               // delay 1, bypassable
  const uint8_t zone2[] = {kZoneInstantFire, 0, 0};
  memcpy(data, zone1, 3);
  memcpy(data + 3, zone2, 3);
  data[31 * 3] = 8;  // zone 32: instant
  data[31 * 3 + 1] = 1;
  ZoneDefinition defs[kZoneCount];
  parseZoneDefinitions(data, defs);
  TEST_ASSERT_EQUAL(1, defs[0].type);
  TEST_ASSERT_EQUAL_HEX8(0x40, defs[0].options);
  TEST_ASSERT_EQUAL(kZoneInstantFire, defs[1].type);
  TEST_ASSERT_EQUAL(kZoneDisabled, defs[2].type);
  TEST_ASSERT_EQUAL(8, defs[31].type);
  TEST_ASSERT_EQUAL(1, defs[31].partition);

  TEST_ASSERT_EQUAL_STRING("smoke", zoneDeviceClass(kZoneDelayedFire));
  TEST_ASSERT_EQUAL_STRING("moisture", zoneDeviceClass(kZoneWater24h));
  TEST_ASSERT_NULL(zoneDeviceClass(1));
  TEST_ASSERT_NULL(zoneDeviceClass(8));

  TEST_ASSERT_EQUAL_STRING("Disabled", zoneTypeName(kZoneDisabled));
  TEST_ASSERT_EQUAL_STRING("Entry Delay 1", zoneTypeName(1));
  TEST_ASSERT_EQUAL_STRING("Follow (Sleep/Full Arm)", zoneTypeName(6));
  TEST_ASSERT_EQUAL_STRING("Instant", zoneTypeName(8));
  TEST_ASSERT_EQUAL_STRING("Instant (Full Arm)", zoneTypeName(10));
  TEST_ASSERT_EQUAL_STRING("Instant Fire", zoneTypeName(kZoneInstantFire));
  TEST_ASSERT_EQUAL_STRING("24Hr. Panic", zoneTypeName(kZonePanic24h));
  TEST_ASSERT_EQUAL_STRING("Instant No Pre-Alarm", zoneTypeName(23));
  TEST_ASSERT_EQUAL_STRING("Keyswitch Momentary", zoneTypeName(26));
  TEST_ASSERT_NULL(zoneTypeName(27));
  TEST_ASSERT_NULL(zoneTypeName(33));
  TEST_ASSERT_NULL(zoneTypeName(255));
}

static void test_zone_partition_index() {
  // Events and topics count the partitions from 0, the definitions from 1
  TEST_ASSERT_EQUAL(0, zonePartitionIndex(kZonePartition1));
  TEST_ASSERT_EQUAL(1, zonePartitionIndex(kZonePartition2));
  // A zone of both partitions is listed once, under the first: never under a partition that doesn't exist
  TEST_ASSERT_EQUAL(0, zonePartitionIndex(kZoneBothPartitions));
  // ...as is a zone whose assignment is none of them (an unused zone has 0)
  TEST_ASSERT_EQUAL(0, zonePartitionIndex(0));
  TEST_ASSERT_EQUAL(0, zonePartitionIndex(4));
  TEST_ASSERT_EQUAL(0, zonePartitionIndex(255));
}

static void test_events_with_a_zone_label() {
  // Opening and closing, and what else the panel reports of one zone
  const uint8_t zoneEvents[] = {0, 1, 12, 14, 16, 17, 18, 19, 20, 21, 24, 28, 35, 36, 37,
                                38, 39, 41, 42, 43, 49, 50, 51, 52, 58, 59};
  bool expected[256] = {false};
  for (uint8_t event : zoneEvents) {
    expected[event] = true;
  }
  // Every other event has a user's label (29, 31-33: who armed or disarmed), a module's, or none
  for (int event = 0; event < 256; event++) {
    TEST_ASSERT_EQUAL_MESSAGE(expected[event], eventHasZoneLabel((uint8_t)event), "event");
  }
  TEST_ASSERT_FALSE(eventHasZoneLabel(2));   // partition status
  TEST_ASSERT_FALSE(eventHasZoneLabel(29));  // arming by a user
  TEST_ASSERT_FALSE(eventHasZoneLabel(31));  // disarming by a user
  TEST_ASSERT_FALSE(eventHasZoneLabel(44));  // new trouble
  TEST_ASSERT_FALSE(eventHasZoneLabel(53));  // wireless module supervision trouble
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_start_frame);
  RUN_TEST(test_memory_read_frames);
  RUN_TEST(test_control_and_setdate_frames);
  RUN_TEST(test_set_date_delay);
  RUN_TEST(test_code_fingerprint);
  RUN_TEST(test_login_frame);
  RUN_TEST(test_frame_validation);
  RUN_TEST(test_label_to_utf8);
  RUN_TEST(test_user_code);
  RUN_TEST(test_user_code_validation);
  RUN_TEST(test_wipe_memory);
  RUN_TEST(test_command_names_and_subcommands);
  RUN_TEST(test_command_json);
  RUN_TEST(test_command_json_of_a_user);
  RUN_TEST(test_status_blocks);
  RUN_TEST(test_voltages);
  RUN_TEST(test_panel_info);
  RUN_TEST(test_zone_definitions);
  RUN_TEST(test_zone_partition_index);
  RUN_TEST(test_events_with_a_zone_label);
  return UNITY_END();
}
