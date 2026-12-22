// Cryptography bound to this board, for everything the bridge must keep secret on its flash (so far the portal
// password; later user codes, one-time-password secrets, private keys).
//
// The board's key comes from two things:
// - a 256-bit random secret, made by the chip's hardware random number generator at the first start and kept in
//   the NVS flash partition. A firmware update (USB or OTA) leaves it alone; only erasing the whole flash removes
//   it, together with everything it protects.
// - the chip's factory MAC address (eFuse), so the secret alone, copied to another chip, is useless.
// From them, HKDF-SHA256 derives a separate AES-256 key per purpose. Data is sealed with AES-256-GCM, which also
// detects any change to it.
//
// The MAC address alone would be a poor key: every Wi-Fi frame of the board carries it. The random secret is what
// keeps the key from being worked out by someone who only has the settings files (a backup, a download).
//
// What this can't do: stop someone who has the board in their hands. Without flash encryption (an eFuse setting
// that can't be undone and makes development harder) the whole flash can be read over USB, the secret included.
//
// Uses the PSA Crypto API of the SDK's Mbed TLS, with the chip's AES and SHA hardware.
#ifndef DEVICE_CRYPTO_H
#define DEVICE_CRYPTO_H

#include <PortalPassword.h>

// Load the board's secret (making it at the first start) and test the crypto with known answers. Call once at
// start, after Wi-Fi is switched on: the random number generator needs the radio. False when something failed;
// then nothing can be sealed, unsealed or hashed. A secret that is there but couldn't be read is such a failure
// and is left as it is, for the next start: a new one in its place would lose everything the old one sealed.
bool deviceCryptoBegin();
bool deviceCryptoWorks();

// seal() and unseal() for this board, the password hash and random numbers.
portal::Crypto& deviceCrypto();

// PBKDF2 rounds for a new password hash: as many as this board does in PasswordHashMs, measured once, within
// PasswordHashMinRounds and PasswordHashMaxRounds (main.h). On an ESP32 that is the lower limit, about 1.2 s. A
// check of a password takes as long, and the bridge does nothing else meanwhile.
uint32_t passwordHashRounds();

#endif
