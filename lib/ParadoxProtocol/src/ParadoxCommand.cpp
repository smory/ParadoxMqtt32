#include "ParadoxCommand.h"

#include <ArduinoJson.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

namespace paradox {

static bool equalsIgnoreCase(const char* a, const char* b) {
  while (*a && *b) {
    if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
      return false;
    }
    a++;
    b++;
  }
  return *a == *b;
}

uint8_t commandFromName(const char* name) {
  struct Entry {
    const char* name;
    uint8_t command;
  };
  static const Entry kEntries[] = {
      {"stay", kCmdStayArm},       {"0", kCmdStayArm},       {"arm", kCmdFullArm},
      {"1", kCmdFullArm},          {"sleep", kCmdSleepArm},  {"2", kCmdSleepArm},
      {"disarm", kCmdDisarm},      {"3", kCmdDisarm},        {"bypass", kCmdBypass},
      {"10", kCmdBypass},          {"pgm_on", kCmdPgmOn},    {"pgmon", kCmdPgmOn},
      {"pgm_off", kCmdPgmOff},     {"pgmoff", kCmdPgmOff},   {"panelstatus", kCmdPanelStatus},
      {"setdate", kCmdSetDate},    {"armstate", kCmdArmState},   {"readzones", kCmdReadZones},
  };
  for (size_t i = 0; i < sizeof(kEntries) / sizeof(kEntries[0]); i++) {
    if (equalsIgnoreCase(name, kEntries[i].name)) {
      return kEntries[i].command;
    }
  }
  return kCmdNone;
}

// One pair of code digits starting at offset (missing characters count as none).
static uint8_t codePair(const char* password, size_t offset) {
  char pair[3] = {0, 0, 0};
  size_t length = strlen(password);
  for (size_t i = 0; i < 2 && offset + i < length; i++) {
    pair[i] = password[offset + i];
  }
  unsigned long value = strtoul(pair, NULL, 16);
  if (value < 10) {
    value += 160;
  }
  return value & 0xFF;
}

UserCode parseUserCode(const char* password, bool sixDigitCode) {
  UserCode code;
  code.bytes[0] = codePair(password, 0);
  code.bytes[1] = codePair(password, 2);
  code.bytes[2] = sixDigitCode ? codePair(password, 4) : 0xFF;
  return code;
}

uint32_t codeFingerprint(const UserCode& code, uint32_t salt) {
  // FNV-1a over the salt and the code bytes
  uint32_t hash = 2166136261u;
  uint8_t input[7] = {(uint8_t)(salt >> 24), (uint8_t)(salt >> 16), (uint8_t)(salt >> 8), (uint8_t)salt,
                      code.bytes[0], code.bytes[1], code.bytes[2]};
  for (size_t i = 0; i < sizeof(input); i++) {
    hash ^= input[i];
    hash *= 16777619u;
  }
  return hash;
}

uint8_t parseSubcommand(const char* text) {
  char buf[4] = {0, 0, 0, 0};
  strncpy(buf, text, 3);
  return strtoul(buf, NULL, 0) & 0xFF;
}

// A JSON value as text: strings as they are, anything else as JSON ("3", "null", "true").
static void valueAsText(JsonVariantConst value, char* out, size_t outSize) {
  if (value.is<const char*>()) {
    strncpy(out, value.as<const char*>(), outSize - 1);
    out[outSize - 1] = 0;
  } else {
    serializeJson(value, out, outSize);
  }
}

bool parseCommandJson(char* payload, size_t length, bool sixDigitCode, Command& out) {
  DynamicJsonDocument root(256);
  if (length > 256) {
    length = 256;
  }
  if (deserializeJson(root, payload, length)) {
    return false;
  }

  char password[16];
  valueAsText(root["password"], password, sizeof(password));

  char subcommand[16] = "0";
  if (root.containsKey("Subcommand")) {
    valueAsText(root["Subcommand"], subcommand, sizeof(subcommand));
  }

  char command[24] = "";
  if (root.containsKey("Command")) {
    valueAsText(root["Command"], command, sizeof(command));
  }
  if (root.containsKey("SecuritySystemTargetState")) {
    valueAsText(root["SecuritySystemTargetState"], command, sizeof(command));
  }

  out.code = parseUserCode(password, sixDigitCode);
  out.command = commandFromName(command);
  out.subcommand = parseSubcommand(subcommand);

  // Don't leave the code on the stack longer than needed
  memset(password, 0, sizeof(password));
  return true;
}

}  // namespace paradox
