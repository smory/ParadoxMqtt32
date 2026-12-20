// The portal password: its rules, and the record that is stored instead of it.
//
// The password itself is never stored. Stored is a slow salted hash of it (PBKDF2-HMAC-SHA256), encrypted with a
// key that only this board has (AES-256-GCM, see Crypto). So the stored text is useless on another board, and
// whoever does get the board's key still has to guess the password, one slow hash per guess.
#ifndef PORTAL_PASSWORD_H
#define PORTAL_PASSWORD_H

#include <stddef.h>
#include <stdint.h>

namespace portal {

const size_t kMinPasswordLength = 6;   // characters
const size_t kMaxPasswordLength = 64;  // bytes

enum class PasswordProblem { None, TooShort, TooLong, Mismatch };

// Check a new password, typed twice.
PasswordProblem checkNewPassword(const char* password, const char* repeat);
// A sentence for the user, NULL for None.
const char* passwordProblemText(PasswordProblem problem);

// The cryptography the portal needs. The board implements it with the chip's crypto library and a key bound to
// the board (src/DeviceCrypto); the tests use a stand-in.
class Crypto {
 public:
  virtual ~Crypto() {}

  virtual bool random(uint8_t* out, size_t size) = 0;

  // Slow hash of a password: PBKDF2-HMAC-SHA256 with this salt and number of rounds.
  virtual bool passwordHash(const char* password, const uint8_t* salt, size_t saltSize, uint32_t rounds,
                            uint8_t* out, size_t outSize) = 0;

  // Encrypt data so that only this board can read it back, and only for the same purpose (a short name such as
  // "portal-password": data sealed for one purpose can't be passed off as data for another). The sealed form is
  // at most kSealOverhead bytes longer. False when out is too small or the crypto fails.
  virtual bool seal(const char* purpose, const uint8_t* plain, size_t plainSize, uint8_t* out, size_t outSize,
                    size_t* sealedSize) = 0;
  // False when sealed wasn't made by this board for this purpose, or was changed since.
  virtual bool unseal(const char* purpose, const uint8_t* sealed, size_t sealedSize, uint8_t* out, size_t outSize,
                      size_t* plainSize) = 0;
};

const size_t kSealOverhead = 1 + 12 + 16;  // format version, nonce, authentication tag

const size_t kPasswordSaltSize = 16;
const size_t kPasswordHashSize = 32;
// The record: format version, rounds (4 bytes, big-endian), salt, hash
const size_t kPasswordRecordSize = 1 + 4 + kPasswordSaltSize + kPasswordHashSize;
// The stored password: the sealed record as hex text
const size_t kStoredPasswordLength = 2 * (kPasswordRecordSize + kSealOverhead);

// Make the stored form of a password. out needs kStoredPasswordLength + 1 bytes. rounds: see Crypto::passwordHash;
// the record keeps it, so it can change later without breaking saved passwords.
bool makeStoredPassword(Crypto& crypto, const char* password, uint32_t rounds, char* out, size_t outSize);

enum class PasswordCheck {
  Match,
  Wrong,
  Unreadable,  // stored wasn't made by this board, or is damaged: no password can match it
};

PasswordCheck checkPassword(Crypto& crypto, const char* stored, const char* password);

// False when checkPassword() would answer Unreadable.
bool storedPasswordReadable(Crypto& crypto, const char* stored);

}  // namespace portal

#endif
