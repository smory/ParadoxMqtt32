#include "UserTotp.h"

#include <string.h>

#include <PortalText.h>

namespace usercore {

namespace {

const size_t kBlockSize = 64;

struct Sha1 {
  uint32_t state[5];
  uint64_t length;  // bytes taken so far
  uint8_t block[kBlockSize];
  size_t used;      // bytes waiting in block
};

uint32_t rotateLeft(uint32_t value, int bits) {
  return (value << bits) | (value >> (32 - bits));
}

void compress(Sha1& sha, const uint8_t* block) {
  uint32_t w[80];
  for (int i = 0; i < 16; i++) {
    w[i] = (static_cast<uint32_t>(block[4 * i]) << 24) | (static_cast<uint32_t>(block[4 * i + 1]) << 16) |
           (static_cast<uint32_t>(block[4 * i + 2]) << 8) | block[4 * i + 3];
  }
  for (int i = 16; i < 80; i++) {
    w[i] = rotateLeft(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
  }
  uint32_t a = sha.state[0];
  uint32_t b = sha.state[1];
  uint32_t c = sha.state[2];
  uint32_t d = sha.state[3];
  uint32_t e = sha.state[4];
  for (int i = 0; i < 80; i++) {
    uint32_t f;
    uint32_t k;
    if (i < 20) {
      f = (b & c) | (~b & d);
      k = 0x5A827999u;
    } else if (i < 40) {
      f = b ^ c ^ d;
      k = 0x6ED9EBA1u;
    } else if (i < 60) {
      f = (b & c) | (b & d) | (c & d);
      k = 0x8F1BBCDCu;
    } else {
      f = b ^ c ^ d;
      k = 0xCA62C1D6u;
    }
    uint32_t next = rotateLeft(a, 5) + f + e + k + w[i];
    e = d;
    d = c;
    c = rotateLeft(b, 30);
    b = a;
    a = next;
  }
  sha.state[0] += a;
  sha.state[1] += b;
  sha.state[2] += c;
  sha.state[3] += d;
  sha.state[4] += e;
  portal::wipe(w, sizeof(w));  // made from the block, which can be a key
}

void begin(Sha1& sha) {
  sha.state[0] = 0x67452301u;
  sha.state[1] = 0xEFCDAB89u;
  sha.state[2] = 0x98BADCFEu;
  sha.state[3] = 0x10325476u;
  sha.state[4] = 0xC3D2E1F0u;
  sha.length = 0;
  sha.used = 0;
}

void update(Sha1& sha, const uint8_t* data, size_t size) {
  sha.length += size;
  while (size > 0) {
    size_t part = kBlockSize - sha.used;
    if (part > size) {
      part = size;
    }
    memcpy(sha.block + sha.used, data, part);
    sha.used += part;
    data += part;
    size -= part;
    if (sha.used == kBlockSize) {
      compress(sha, sha.block);
      sha.used = 0;
    }
  }
}

void finish(Sha1& sha, uint8_t* out) {
  uint64_t bits = sha.length * 8;
  static const uint8_t kOne = 0x80;
  static const uint8_t kZero = 0x00;
  update(sha, &kOne, 1);
  while (sha.used != kBlockSize - 8) {
    update(sha, &kZero, 1);
  }
  uint8_t length[8];
  for (int i = 0; i < 8; i++) {
    length[i] = static_cast<uint8_t>(bits >> (56 - 8 * i));
  }
  update(sha, length, sizeof(length));
  for (int i = 0; i < 5; i++) {
    out[4 * i] = static_cast<uint8_t>(sha.state[i] >> 24);
    out[4 * i + 1] = static_cast<uint8_t>(sha.state[i] >> 16);
    out[4 * i + 2] = static_cast<uint8_t>(sha.state[i] >> 8);
    out[4 * i + 3] = static_cast<uint8_t>(sha.state[i]);
  }
  portal::wipe(&sha, sizeof(sha));
}

const char kBase32[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";

// The value of a Base32 character, -1 when it isn't one.
int base32Value(char c) {
  if (c >= 'A' && c <= 'Z') {
    return c - 'A';
  }
  if (c >= 'a' && c <= 'z') {
    return c - 'a';
  }
  if (c >= '2' && c <= '7') {
    return c - '2' + 26;
  }
  return -1;
}

}  // namespace

void sha1(const uint8_t* data, size_t size, uint8_t* out) {
  Sha1 sha;
  begin(sha);
  update(sha, data, size);
  finish(sha, out);
}

void hmacSha1(const uint8_t* key, size_t keySize, const uint8_t* message, size_t messageSize, uint8_t* out) {
  uint8_t pad[kBlockSize];
  uint8_t inner[kSha1Size];
  uint8_t shortKey[kSha1Size];
  if (keySize > kBlockSize) {
    // A key longer than a block counts as its hash
    sha1(key, keySize, shortKey);
    key = shortKey;
    keySize = sizeof(shortKey);
  }

  Sha1 sha;
  memset(pad, 0x36, sizeof(pad));
  for (size_t i = 0; i < keySize; i++) {
    pad[i] ^= key[i];
  }
  begin(sha);
  update(sha, pad, sizeof(pad));
  update(sha, message, messageSize);
  finish(sha, inner);

  memset(pad, 0x5C, sizeof(pad));
  for (size_t i = 0; i < keySize; i++) {
    pad[i] ^= key[i];
  }
  begin(sha);
  update(sha, pad, sizeof(pad));
  update(sha, inner, sizeof(inner));
  finish(sha, out);

  portal::wipe(pad, sizeof(pad));
  portal::wipe(inner, sizeof(inner));
  portal::wipe(shortKey, sizeof(shortKey));
}

uint32_t otpStep(uint64_t unixSeconds) {
  return static_cast<uint32_t>(unixSeconds / kOtpStepSeconds);
}

uint32_t otpCode(const uint8_t* key, size_t keySize, uint64_t step) {
  uint8_t counter[8];
  for (int i = 0; i < 8; i++) {
    counter[i] = static_cast<uint8_t>(step >> (56 - 8 * i));
  }
  uint8_t hash[kSha1Size];
  hmacSha1(key, keySize, counter, sizeof(counter), hash);
  // RFC 4226: four bytes from where the last byte's low half points, without the top bit
  size_t offset = hash[kSha1Size - 1] & 0x0F;
  uint32_t binary = (static_cast<uint32_t>(hash[offset] & 0x7F) << 24) |
                    (static_cast<uint32_t>(hash[offset + 1]) << 16) |
                    (static_cast<uint32_t>(hash[offset + 2]) << 8) | hash[offset + 3];
  portal::wipe(hash, sizeof(hash));
  return binary % 1000000u;
}

void formatOtpCode(uint32_t code, char* out) {
  for (size_t i = kOtpDigits; i > 0; i--) {
    out[i - 1] = static_cast<char>('0' + code % 10);
    code /= 10;
  }
  out[kOtpDigits] = 0;
}

bool looksLikeOtpCode(const char* text) {
  if (text == NULL) {
    return false;
  }
  for (size_t i = 0; i < kOtpDigits; i++) {
    if (text[i] < '0' || text[i] > '9') {
      return false;  // also at the terminating zero of a shorter one
    }
  }
  return text[kOtpDigits] == 0;
}

bool base32Decode(const char* text, uint8_t* out, size_t outSize, size_t* outLength) {
  uint32_t bits = 0;
  int bitCount = 0;
  size_t length = 0;
  bool ended = false;  // "=" seen: only more of them may follow
  bool decoded = text != NULL;
  for (const char* at = text; decoded && *at != 0; at++) {
    if (*at == ' ' || *at == '-') {
      continue;
    }
    if (*at == '=') {
      ended = true;
      continue;
    }
    int value = base32Value(*at);
    if (value < 0 || ended) {
      decoded = false;
      break;
    }
    bits = (bits << 5) | static_cast<uint32_t>(value);
    bitCount += 5;
    if (bitCount >= 8) {
      if (length == outSize) {
        decoded = false;
        break;
      }
      bitCount -= 8;
      out[length++] = static_cast<uint8_t>(bits >> bitCount);
    }
  }
  bits = 0;
  if (decoded) {
    *outLength = length;
  }
  return decoded;
}

size_t base32Length(size_t size) {
  return (size * 8 + 4) / 5;
}

void base32Encode(const uint8_t* data, size_t size, char* out) {
  uint32_t bits = 0;
  int bitCount = 0;
  size_t length = 0;
  for (size_t i = 0; i < size; i++) {
    bits = (bits << 8) | data[i];
    bitCount += 8;
    while (bitCount >= 5) {
      bitCount -= 5;
      out[length++] = kBase32[(bits >> bitCount) & 0x1F];
    }
  }
  if (bitCount > 0) {
    out[length++] = kBase32[(bits << (5 - bitCount)) & 0x1F];
  }
  out[length] = 0;
  bits = 0;
}

bool otpSelfTest() {
  // RFC 6238, appendix B: the key "12345678901234567890" at 1111111109 s gives 07081804 with eight digits
  static const uint8_t kKey[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9', '0',
                                 '1', '2', '3', '4', '5', '6', '7', '8', '9', '0'};
  char code[kOtpDigits + 1];
  formatOtpCode(otpCode(kKey, sizeof(kKey), otpStep(1111111109u)), code);
  return strcmp(code, "081804") == 0;
}

}  // namespace usercore
