#include "ParadoxCommand.h"

#include <ArduinoJson.h>
#include <ctype.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace paradox {

// ArduinoJson 7 copies every string it parses into heap blocks that it frees without clearing them. A command
// carries the user code, so the command parser uses this allocator: it clears each block before freeing it.
class WipingAllocator : public ArduinoJson::Allocator {
 public:
  void* allocate(size_t size) override {
    Header* block = static_cast<Header*>(malloc(sizeof(Header) + size));
    if (block == NULL) {
      return NULL;
    }
    block->size = size;
    return block + 1;
  }

  void deallocate(void* ptr) override {
    if (ptr == NULL) {
      return;
    }
    Header* block = static_cast<Header*>(ptr) - 1;
    wipeMemory(block, sizeof(Header) + block->size);
    free(block);
  }

  void* reallocate(void* ptr, size_t newSize) override {
    if (ptr == NULL) {
      return allocate(newSize);
    }
    // Always a new block, so the old one is cleared before it is freed
    void* moved = allocate(newSize);
    if (moved == NULL) {
      return NULL;
    }
    size_t oldSize = (static_cast<Header*>(ptr) - 1)->size;
    memcpy(moved, ptr, oldSize < newSize ? oldSize : newSize);
    deallocate(ptr);
    return moved;
  }

 private:
  union Header {
    size_t size;
    max_align_t align;  // keeps the block that follows aligned like malloc()'s
  };
};

void wipeMemory(void* data, size_t size) {
  volatile uint8_t* bytes = static_cast<volatile uint8_t*>(data);
  while (size-- > 0) {
    *bytes++ = 0;
  }
}

// A key that is present, also with a null value (what containsKey() did before ArduinoJson 7).
static bool hasKey(JsonDocument& doc, const char* key) {
  return doc[key].is<JsonVariantConst>();
}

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
  wipeMemory(pair, sizeof(pair));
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

bool isValidUserCode(const char* password, bool sixDigitCode) {
  size_t digits = sixDigitCode ? 6 : 4;
  for (size_t i = 0; i < digits; i++) {
    if (password[i] < '0' || password[i] > '9') {
      return false;  // also at the terminating zero of a shorter one
    }
  }
  return password[digits] == '\0';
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

// The name of a bridge user: text of 1 to kCommandUserMaxLength bytes, in lower case (names are kept that way).
// Anything else gives "", which is nobody's name. A longer name is not cut short: its start could be a name.
static void readUserName(JsonVariantConst value, char* out) {
  out[0] = 0;
  const char* text = value.as<const char*>();
  if (text == NULL) {
    return;
  }
  size_t length = strlen(text);
  if (length == 0 || length > kCommandUserMaxLength) {
    return;
  }
  for (size_t i = 0; i <= length; i++) {
    out[i] = static_cast<char>(tolower(static_cast<unsigned char>(text[i])));
  }
}

// A one-time code: six digits as text, or a whole number up to 999999, which gets its leading zeros back
// (JSON numbers have none). Anything else gives "", which is no code.
static void readOtp(JsonVariantConst value, char* out) {
  out[0] = 0;
  if (value.is<const char*>()) {
    const char* text = value.as<const char*>();
    if (strlen(text) != kCommandOtpDigits) {
      return;
    }
    for (size_t i = 0; i < kCommandOtpDigits; i++) {
      if (text[i] < '0' || text[i] > '9') {
        return;
      }
    }
    memcpy(out, text, kCommandOtpDigits + 1);
  } else if (value.is<unsigned long>()) {
    unsigned long number = value.as<unsigned long>();
    if (number <= 999999ul) {
      snprintf(out, kCommandOtpDigits + 1, "%06lu", number);
    }
  }
}

bool parseCommandJson(const char* payload, size_t length, bool sixDigitCode, Command& out) {
  WipingAllocator allocator;
  JsonDocument root(&allocator);
  if (length > 256) {
    length = 256;
  }
  if (deserializeJson(root, payload, length)) {
    return false;
  }

  // A command of a bridge user carries no panel code: whatever its "password" says is left unread
  out.byUser = hasKey(root, "user");
  readUserName(root["user"], out.user);
  readOtp(root["otp"], out.otp);

  char password[16] = "";
  if (!out.byUser) {
    valueAsText(root["password"], password, sizeof(password));
  }

  char subcommand[16] = "0";
  if (hasKey(root, "Subcommand")) {
    valueAsText(root["Subcommand"], subcommand, sizeof(subcommand));
  }

  char command[24] = "";
  if (hasKey(root, "Command")) {
    valueAsText(root["Command"], command, sizeof(command));
  }
  if (hasKey(root, "SecuritySystemTargetState")) {
    valueAsText(root["SecuritySystemTargetState"], command, sizeof(command));
  }

  out.code = parseUserCode(password, sixDigitCode);
  out.codeValid = !out.byUser && isValidUserCode(password, sixDigitCode);
  out.command = commandFromName(command);
  out.subcommand = parseSubcommand(subcommand);

  // Don't leave the code on the stack longer than needed
  wipeMemory(password, sizeof(password));
  return true;
}

}  // namespace paradox
