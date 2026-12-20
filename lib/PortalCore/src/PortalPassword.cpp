#include "PortalPassword.h"

#include <string.h>

#include "PortalText.h"

namespace portal {

static const char kPurpose[] = "portal-password";
static const uint8_t kRecordVersion = 1;
// Rounds a record may ask for. The limit keeps a damaged or forged record from blocking the bridge for minutes.
static const uint32_t kMaxRounds = 1000000;

PasswordProblem checkNewPassword(const char* password, const char* repeat) {
  if (characterCount(password) < kMinPasswordLength) {
    return PasswordProblem::TooShort;
  }
  if (strlen(password) > kMaxPasswordLength) {
    return PasswordProblem::TooLong;
  }
  if (strcmp(password, repeat) != 0) {
    return PasswordProblem::Mismatch;
  }
  return PasswordProblem::None;
}

const char* passwordProblemText(PasswordProblem problem) {
  switch (problem) {
    case PasswordProblem::TooShort:
      return "The portal password must have at least 6 characters.";
    case PasswordProblem::TooLong:
      return "The portal password is too long (at most 64 bytes).";
    case PasswordProblem::Mismatch:
      return "The two portal passwords aren't the same.";
    case PasswordProblem::None:
      break;
  }
  return NULL;
}

struct PasswordRecord {
  uint32_t rounds;
  uint8_t salt[kPasswordSaltSize];
  uint8_t hash[kPasswordHashSize];
};

static void packRecord(const PasswordRecord& record, uint8_t* out) {
  out[0] = kRecordVersion;
  out[1] = static_cast<uint8_t>(record.rounds >> 24);
  out[2] = static_cast<uint8_t>(record.rounds >> 16);
  out[3] = static_cast<uint8_t>(record.rounds >> 8);
  out[4] = static_cast<uint8_t>(record.rounds);
  memcpy(out + 5, record.salt, kPasswordSaltSize);
  memcpy(out + 5 + kPasswordSaltSize, record.hash, kPasswordHashSize);
}

static bool unpackRecord(const uint8_t* in, size_t size, PasswordRecord& record) {
  if (size != kPasswordRecordSize || in[0] != kRecordVersion) {
    return false;
  }
  record.rounds = static_cast<uint32_t>(in[1]) << 24 | static_cast<uint32_t>(in[2]) << 16 |
                  static_cast<uint32_t>(in[3]) << 8 | in[4];
  memcpy(record.salt, in + 5, kPasswordSaltSize);
  memcpy(record.hash, in + 5 + kPasswordSaltSize, kPasswordHashSize);
  return record.rounds > 0 && record.rounds <= kMaxRounds;
}

bool makeStoredPassword(Crypto& crypto, const char* password, uint32_t rounds, char* out, size_t outSize) {
  if (outSize < kStoredPasswordLength + 1 || rounds == 0 || rounds > kMaxRounds) {
    return false;
  }
  PasswordRecord record;
  record.rounds = rounds;
  uint8_t packed[kPasswordRecordSize];
  uint8_t sealed[kPasswordRecordSize + kSealOverhead];
  size_t sealedSize = 0;
  bool done = crypto.random(record.salt, sizeof(record.salt)) &&
              crypto.passwordHash(password, record.salt, sizeof(record.salt), rounds, record.hash, sizeof(record.hash));
  if (done) {
    packRecord(record, packed);
    done = crypto.seal(kPurpose, packed, sizeof(packed), sealed, sizeof(sealed), &sealedSize);
  }
  if (done) {
    toHex(sealed, sealedSize, out);
  }
  wipe(&record, sizeof(record));
  wipe(packed, sizeof(packed));
  return done;
}

static bool readStoredPassword(Crypto& crypto, const char* stored, PasswordRecord& record) {
  uint8_t sealed[kPasswordRecordSize + kSealOverhead];
  uint8_t packed[kPasswordRecordSize];
  size_t sealedSize = 0;
  size_t packedSize = 0;
  bool readable = stored != NULL && fromHex(stored, sealed, sizeof(sealed), &sealedSize) &&
                  crypto.unseal(kPurpose, sealed, sealedSize, packed, sizeof(packed), &packedSize) &&
                  unpackRecord(packed, packedSize, record);
  wipe(packed, sizeof(packed));
  return readable;
}

PasswordCheck checkPassword(Crypto& crypto, const char* stored, const char* password) {
  PasswordRecord record;
  if (!readStoredPassword(crypto, stored, record)) {
    wipe(&record, sizeof(record));
    return PasswordCheck::Unreadable;
  }
  uint8_t hash[kPasswordHashSize];
  bool match = crypto.passwordHash(password, record.salt, sizeof(record.salt), record.rounds, hash, sizeof(hash)) &&
               sameBytes(hash, record.hash, sizeof(hash));
  wipe(hash, sizeof(hash));
  wipe(&record, sizeof(record));
  return match ? PasswordCheck::Match : PasswordCheck::Wrong;
}

bool storedPasswordReadable(Crypto& crypto, const char* stored) {
  PasswordRecord record;
  bool readable = readStoredPassword(crypto, stored, record);
  wipe(&record, sizeof(record));
  return readable;
}

}  // namespace portal
