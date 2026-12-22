// One-time codes as authenticator apps make them: TOTP (RFC 6238) on HOTP (RFC 4226), with what every app
// uses unless told otherwise: HMAC-SHA1, 6 digits, a new code every 30 seconds. And the key's text form,
// Base32 (RFC 4648), as the apps take it.
//
// SHA-1 is written out here and not taken from the board's crypto library, so the code the board runs is the
// code the tests run on the computer, against the RFCs' test vectors. For the board, selfTest() checks one of
// them again at start. (SHA-1 is broken for signatures, where an attacker picks both messages. HMAC-SHA1 with
// a secret key isn't affected, and it is what the apps speak.)
#ifndef USER_TOTP_H
#define USER_TOTP_H

#include <stddef.h>
#include <stdint.h>

namespace usercore {

const size_t kSha1Size = 20;

void sha1(const uint8_t* data, size_t size, uint8_t* out);
// The key may have any length. What the function kept of the key is cleared before it returns.
void hmacSha1(const uint8_t* key, size_t keySize, const uint8_t* message, size_t messageSize, uint8_t* out);

const uint32_t kOtpStepSeconds = 30;
const size_t kOtpDigits = 6;

// The time step a time (seconds since 1970, UTC) is in. One code belongs to each step.
uint32_t otpStep(uint64_t unixSeconds);

// The code of a step, 0 to 999999.
uint32_t otpCode(const uint8_t* key, size_t keySize, uint64_t step);

// A code as its six digits. out needs kOtpDigits + 1 bytes.
void formatOtpCode(uint32_t code, char* out);

// True for exactly six digits.
bool looksLikeOtpCode(const char* text);

// Base32 text to bytes, as people type a key: upper or lower case, with spaces or hyphens between groups, with
// or without "=" at the end. False for any other character and when the bytes don't fit; out may be changed
// then. Bits left over at the end (less than a byte) are dropped, as the apps do.
bool base32Decode(const char* text, uint8_t* out, size_t outSize, size_t* outLength);

// Bytes to Base32 text, upper case, without "=". out needs base32Length(size) + 1 bytes.
size_t base32Length(size_t size);
void base32Encode(const uint8_t* data, size_t size, char* out);

// One of RFC 6238's test vectors, computed again: false when this build computes something else.
bool otpSelfTest();

}  // namespace usercore

#endif
