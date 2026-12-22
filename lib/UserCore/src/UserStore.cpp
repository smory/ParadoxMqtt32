#include "UserStore.h"

#include <string.h>

#include <PortalText.h>

#include "UserTotp.h"

namespace usercore {

const char kSealPurpose[] = "panel-user";

namespace {

// The sealed record: format version, what the user may do, the name, the panel code and the key, each filled
// up with zeros to its longest length.
const uint8_t kRecordVersion = 1;
const size_t kAtVersion = 0;
const size_t kAtPermissions = 1;
const size_t kAtName = 2;
const size_t kAtCode = kAtName + kNameMaxLength + 1;
const size_t kAtKeySize = kAtCode + kCodeMaxDigits + 1;
const size_t kAtKey = kAtKeySize + 1;
static_assert(kAtKey + kKeyMaxBytes == kSecretRecordSize, "the record's parts must add up to its size");

// In the order of the permissions' bits
const char* const kPermissionLabels[kPermissionCount] = {
    "Disarm", "Arm", "Arm stay", "Arm sleep", "Bypass zones", "Read the status", "Switch outputs (PGM)",
    "Set the panel clock",
};

// A panel code: 4 or 6 digits. Which of the two the panel takes is for the bridge to say.
bool looksLikeCode(const char* code) {
  size_t length = 0;
  while (length <= kCodeMaxDigits && code[length] != 0) {
    if (code[length] < '0' || code[length] > '9') {
      return false;
    }
    length++;
  }
  return length == 4 || length == 6;
}

bool nameCharacter(char c) {
  return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
}

}  // namespace

const char* permissionLabel(size_t index) {
  return index < kPermissionCount ? kPermissionLabels[index] : NULL;
}

uint8_t permissionForCommand(uint8_t command) {
  switch (command) {
    case paradox::kCmdDisarm:
      return kMayDisarm;
    case paradox::kCmdFullArm:
      return kMayArm;
    case paradox::kCmdStayArm:
    case paradox::kCmdStayArm2:
      return kMayStay;
    case paradox::kCmdSleepArm:
      return kMaySleep;
    case paradox::kCmdBypass:
      return kMayBypass;
    case paradox::kCmdPanelStatus:
    case paradox::kCmdArmState:
    case paradox::kCmdReadZones:
      return kMayStatus;
    case paradox::kCmdPgmOn:
    case paradox::kCmdPgmOff:
      return kMayOutputs;
    case paradox::kCmdSetDate:
      return kMaySetClock;
    default:
      return 0;
  }
}

NameProblem checkName(const char* name) {
  if (name == NULL || name[0] == 0) {
    return NameProblem::Empty;
  }
  size_t length = strlen(name);
  if (length > kNameMaxLength) {
    return NameProblem::TooLong;
  }
  for (size_t i = 0; i < length; i++) {
    if (!nameCharacter(name[i])) {
      return NameProblem::BadCharacter;
    }
  }
  return NameProblem::None;
}

const char* nameProblemText(NameProblem problem) {
  switch (problem) {
    case NameProblem::Empty:
      return "Give the user a name.";
    case NameProblem::TooLong:
      return "A user's name has at most 16 characters.";
    case NameProblem::BadCharacter:
      return "A user's name is made of the letters a-z, digits, \"-\", \"_\" and \".\".";
    case NameProblem::None:
      break;
  }
  return NULL;
}

void lowerCase(char* text) {
  for (; *text != 0; text++) {
    if (*text >= 'A' && *text <= 'Z') {
      *text = static_cast<char>(*text - 'A' + 'a');
    }
  }
}

KeyProblem parseKey(const char* text, uint8_t* key, size_t* keySize) {
  // Count first, so that a key that is too long is told apart from one that isn't Base32
  size_t characters = 0;
  bool ended = false;
  for (const char* at = text; *at != 0; at++) {
    if (*at == ' ' || *at == '-') {
      continue;
    }
    if (*at == '=') {
      ended = true;
      continue;
    }
    bool base32 = (*at >= 'A' && *at <= 'Z') || (*at >= 'a' && *at <= 'z') || (*at >= '2' && *at <= '7');
    if (!base32 || ended) {
      return KeyProblem::NotBase32;
    }
    characters++;
  }
  size_t bytes = characters * 5 / 8;
  if (bytes < kKeyMinBytes) {
    return KeyProblem::TooShort;
  }
  if (bytes > kKeyMaxBytes) {
    return KeyProblem::TooLong;
  }
  return base32Decode(text, key, kKeyMaxBytes, keySize) ? KeyProblem::None : KeyProblem::NotBase32;
}

const char* keyProblemText(KeyProblem problem) {
  switch (problem) {
    case KeyProblem::NotBase32:
      return "The key isn't Base32: that has only the letters A-Z and the digits 2-7.";
    case KeyProblem::TooShort:
      return "The key is too short: it needs at least 16 characters.";
    case KeyProblem::TooLong:
      return "The key is too long: at most 64 characters.";
    case KeyProblem::None:
      break;
  }
  return NULL;
}

bool formatKey(const uint8_t* key, size_t keySize, char* out, size_t outSize) {
  char text[(kKeyMaxBytes * 8 + 4) / 5 + 1];
  if (keySize > kKeyMaxBytes) {
    return false;
  }
  base32Encode(key, keySize, text);
  size_t length = strlen(text);
  bool fits = length > 0 && length + (length - 1) / 4 + 1 <= outSize;
  if (fits) {
    size_t used = 0;
    for (size_t i = 0; i < length; i++) {
      if (i > 0 && i % 4 == 0) {
        out[used++] = ' ';
      }
      out[used++] = text[i];
    }
    out[used] = 0;
  }
  portal::wipe(text, sizeof(text));
  return fits;
}

Users::Users() : count_(0), panelCodes_(true), usedStep_(0) {
  memset(users_, 0, sizeof(users_));
}

int Users::find(const char* name) const {
  for (size_t i = 0; i < count_; i++) {
    if (strcmp(users_[i].name, name) == 0) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

bool Users::seal(portal::Crypto& crypto, const char* name, uint8_t permissions, const Secret& secret,
                 uint8_t* sealed) const {
  if (secret.code[kCodeMaxDigits] != 0 || !looksLikeCode(secret.code) || secret.keySize < kKeyMinBytes ||
      secret.keySize > kKeyMaxBytes) {
    return false;
  }
  uint8_t record[kSecretRecordSize];
  memset(record, 0, sizeof(record));
  record[kAtVersion] = kRecordVersion;
  record[kAtPermissions] = permissions;
  memcpy(record + kAtName, name, strlen(name));
  memcpy(record + kAtCode, secret.code, strlen(secret.code));
  record[kAtKeySize] = secret.keySize;
  memcpy(record + kAtKey, secret.key, secret.keySize);
  size_t sealedSize = 0;
  bool done = crypto.seal(kSealPurpose, record, sizeof(record), sealed, kSealedSecretSize, &sealedSize) &&
              sealedSize == kSealedSecretSize;
  portal::wipe(record, sizeof(record));
  return done;
}

bool Users::open(portal::Crypto& crypto, size_t index, Secret* secret) const {
  portal::wipe(secret, sizeof(*secret));
  if (index >= count_) {
    return false;
  }
  const User& user = users_[index];
  uint8_t record[kSecretRecordSize];
  size_t size = 0;
  // Only as this user's record with these rights, and only whole
  bool opened = crypto.unseal(kSealPurpose, user.sealed, kSealedSecretSize, record, sizeof(record), &size) &&
                size == kSecretRecordSize && record[kAtVersion] == kRecordVersion &&
                record[kAtPermissions] == user.permissions && record[kAtName + kNameMaxLength] == 0 &&
                strcmp(reinterpret_cast<const char*>(record) + kAtName, user.name) == 0 &&
                record[kAtCode + kCodeMaxDigits] == 0 &&
                looksLikeCode(reinterpret_cast<const char*>(record) + kAtCode) &&
                record[kAtKeySize] >= kKeyMinBytes && record[kAtKeySize] <= kKeyMaxBytes;
  if (opened) {
    memcpy(secret->code, record + kAtCode, kCodeMaxDigits + 1);
    secret->keySize = record[kAtKeySize];
    memcpy(secret->key, record + kAtKey, kKeyMaxBytes);
  }
  portal::wipe(record, sizeof(record));
  return opened;
}

bool Users::add(portal::Crypto& crypto, const char* name, uint8_t permissions, const Secret& secret) {
  uint8_t sealed[kSealedSecretSize];
  if (count_ == kMaxUsers || checkName(name) != NameProblem::None || find(name) >= 0 ||
      !seal(crypto, name, permissions, secret, sealed)) {
    return false;
  }
  User& user = users_[count_++];
  memset(&user, 0, sizeof(user));
  memcpy(user.name, name, strlen(name) + 1);
  user.permissions = permissions;
  memcpy(user.sealed, sealed, sizeof(sealed));
  user.readable = true;
  // Whatever was accepted so far stays used up for a new user as well: a user removed and added again with the
  // same key starts where the old one stopped
  user.lastStep = usedStep_;
  return true;
}

bool Users::change(portal::Crypto& crypto, size_t index, uint8_t permissions, const Secret& secret) {
  uint8_t sealed[kSealedSecretSize];
  if (index >= count_ || !seal(crypto, users_[index].name, permissions, secret, sealed)) {
    return false;
  }
  User& user = users_[index];
  user.permissions = permissions;
  memcpy(user.sealed, sealed, sizeof(sealed));
  user.readable = true;
  return true;
}

void Users::remove(size_t index) {
  if (index >= count_) {
    return;
  }
  for (size_t i = index; i + 1 < count_; i++) {
    users_[i] = users_[i + 1];
  }
  count_--;
  memset(&users_[count_], 0, sizeof(users_[count_]));
}

void Users::unlock(size_t index) {
  if (index < count_) {
    users_[index].locked = false;
    users_[index].failures = 0;
  }
}

uint32_t Users::lockSecondsLeft(size_t index, uint32_t now) const {
  if (index >= count_ || !users_[index].locked || now >= users_[index].lockedUntil) {
    return 0;
  }
  return users_[index].lockedUntil - now;
}

void Users::toJson(JsonDocument& json) const {
  json["codes"] = panelCodes_ ? 1 : 0;
  JsonArray list = json["users"].to<JsonArray>();
  for (size_t i = 0; i < count_; i++) {
    // From buffers that aren't const: the document then keeps its own copies
    char name[kNameMaxLength + 1];
    char hex[2 * kSealedSecretSize + 1];
    memcpy(name, users_[i].name, sizeof(name));
    portal::toHex(users_[i].sealed, kSealedSecretSize, hex);
    JsonObject entry = list.add<JsonObject>();
    entry["name"] = name;
    entry["may"] = users_[i].permissions;
    entry["secret"] = hex;
  }
}

void Users::fromJson(JsonVariantConst json, portal::Crypto& crypto) {
  memset(users_, 0, sizeof(users_));
  count_ = 0;
  panelCodes_ = (json["codes"] | 1) != 0;
  for (JsonVariantConst entry : json["users"].as<JsonArrayConst>()) {
    if (count_ == kMaxUsers) {
      break;
    }
    const char* name = entry["name"] | "";
    if (checkName(name) != NameProblem::None || find(name) >= 0) {
      continue;
    }
    User& user = users_[count_];
    memcpy(user.name, name, strlen(name) + 1);
    // Rights the file doesn't give as a number from 0 to 255 are no rights. The record then doesn't open
    // either (it holds the rights it was sealed with), and the user shows as unreadable.
    int may = entry["may"] | -1;
    user.permissions = may >= 0 && may <= 255 ? static_cast<uint8_t>(may) : 0;
    const char* hex = entry["secret"] | "";
    size_t size = 0;
    bool whole = portal::fromHex(hex, user.sealed, sizeof(user.sealed), &size) && size == sizeof(user.sealed);
    if (!whole) {
      memset(user.sealed, 0, sizeof(user.sealed));
    }
    user.lastStep = usedStep_;
    count_++;
    Secret secret;
    user.readable = whole && open(crypto, count_ - 1, &secret);
    portal::wipe(&secret, sizeof(secret));
  }
}

void Users::setUsedStep(uint32_t step) {
  usedStep_ = step;
  for (size_t i = 0; i < count_; i++) {
    if (users_[i].lastStep < step) {
      users_[i].lastStep = step;
    }
  }
}

void Users::countFailure(User& user, const OtpLimits& limits, uint32_t now, OtpAnswer& answer) {
  // A run of wrong codes ends with a right one, or when its first one is longer ago than the window
  if (user.failures == 0 || now - user.firstFailureAt > limits.attemptWindowSeconds) {
    user.failures = 0;
    user.firstFailureAt = now;
  }
  user.failures++;
  if (user.failures >= limits.attempts) {
    user.failures = 0;
    user.locked = true;
    user.lockedUntil = now + limits.lockSeconds;
    answer.result = OtpResult::LockedNow;
    answer.lockSeconds = limits.lockSeconds;
  }
}

OtpAnswer Users::checkOtp(portal::Crypto& crypto, UsedSteps& used, const OtpLimits& limits, const char* name,
                          const char* otp, uint8_t command, uint64_t unixSeconds, uint32_t uptimeSeconds) {
  OtpAnswer answer;
  answer.result = OtpResult::Refused;
  answer.user = -1;
  answer.lockSeconds = 0;
  memset(answer.code, 0, sizeof(answer.code));

  int index = name != NULL ? find(name) : -1;
  if (index < 0) {
    return answer;
  }
  answer.user = index;
  User& user = users_[index];

  if (user.locked) {
    if (uptimeSeconds < user.lockedUntil) {
      // Nothing is opened or computed for a locked user, so a flood of codes costs the bridge next to nothing
      answer.result = OtpResult::Locked;
      answer.lockSeconds = user.lockedUntil - uptimeSeconds;
      return answer;
    }
    user.locked = false;
  }

  Secret secret;
  if (!open(crypto, static_cast<size_t>(index), &secret)) {
    answer.result = OtpResult::Unreadable;
    return answer;
  }

  // Every step of the window is computed, also after a match: how long the check takes says nothing about
  // the code. The newest step that matches and wasn't used yet is the one that counts.
  uint32_t now = otpStep(unixSeconds);
  uint32_t first = now > limits.stepsBack ? now - limits.stepsBack : 0;
  uint32_t last = now + limits.stepsAhead;
  // The time has got at least as far as the newest step accepted for anybody, less what the window allows a
  // code to be ahead. A code from before that, less what it allows a code to be behind, is from the past,
  // whatever the clock says now: a clock that was set back makes no old code new, for no user.
  uint32_t window = static_cast<uint32_t>(limits.stepsBack) + limits.stepsAhead;
  uint32_t oldest = usedStep_ > window ? usedStep_ - window : 0;
  bool wellFormed = looksLikeOtpCode(otp);
  bool right = false;
  bool fresh = false;
  uint32_t accepted = 0;
  char expected[kOtpDigits + 1];
  for (uint32_t step = first; step <= last; step++) {
    formatOtpCode(otpCode(secret.key, secret.keySize, step), expected);
    if (wellFormed && portal::sameBytes(expected, otp, kOtpDigits)) {
      right = true;
      if (step > user.lastStep && step >= oldest) {
        fresh = true;
        accepted = step;
      }
    }
  }
  portal::wipe(expected, sizeof(expected));

  if (!right) {
    countFailure(user, limits, uptimeSeconds, answer);
  } else if (!fresh) {
    answer.result = OtpResult::Used;
  } else if (accepted > usedStep_ && !used.keep(accepted)) {
    answer.result = OtpResult::NotKept;
  } else {
    // Used up from here on, whatever becomes of the command
    if (accepted > usedStep_) {
      usedStep_ = accepted;
    }
    user.lastStep = accepted;
    user.failures = 0;
    if ((user.permissions & permissionForCommand(command)) == 0) {
      answer.result = OtpResult::NotAllowed;
    } else {
      answer.result = OtpResult::Accepted;
      memcpy(answer.code, secret.code, sizeof(answer.code));
    }
  }
  portal::wipe(&secret, sizeof(secret));
  return answer;
}

}  // namespace usercore
