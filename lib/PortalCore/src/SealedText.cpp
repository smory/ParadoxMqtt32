#include "SealedText.h"

#include <string.h>

#include "PortalText.h"

namespace portal {

// What is sealed: the label, a zero, then the text filled up with zeros to maxLength + 1 bytes.
static const size_t kMaxPlainSize = kSealedLabelMaxLength + 1 + kSealedTextMaxLength + 1;

static bool sizesFit(const char* label, size_t maxLength) {
  return label != NULL && strlen(label) > 0 && strlen(label) <= kSealedLabelMaxLength && maxLength > 0 &&
         maxLength <= kSealedTextMaxLength;
}

static size_t plainSize(const char* label, size_t maxLength) {
  return strlen(label) + 1 + maxLength + 1;
}

size_t sealedTextLength(const char* label, size_t maxLength) {
  return 2 * (plainSize(label, maxLength) + kSealOverhead);
}

bool sealText(Crypto& crypto, const char* purpose, const char* label, const char* text, size_t maxLength, char* out,
              size_t outSize) {
  if (!sizesFit(label, maxLength) || text == NULL || strlen(text) > maxLength ||
      outSize < sealedTextLength(label, maxLength) + 1) {
    return false;
  }
  uint8_t plain[kMaxPlainSize];
  uint8_t sealed[kMaxPlainSize + kSealOverhead];
  size_t size = plainSize(label, maxLength);
  size_t labelSize = strlen(label) + 1;
  memset(plain, 0, sizeof(plain));
  memcpy(plain, label, labelSize);
  memcpy(plain + labelSize, text, strlen(text));

  size_t sealedSize = 0;
  bool done = crypto.seal(purpose, plain, size, sealed, sizeof(sealed), &sealedSize) &&
              sealedSize == size + kSealOverhead;
  if (done) {
    toHex(sealed, sealedSize, out);
  }
  wipe(plain, sizeof(plain));
  return done;
}

bool unsealText(Crypto& crypto, const char* purpose, const char* label, const char* stored, size_t maxLength,
                char* out, size_t outSize) {
  if (outSize > 0) {
    out[0] = 0;
  }
  if (!sizesFit(label, maxLength) || stored == NULL || outSize < maxLength + 1) {
    return false;
  }
  uint8_t sealed[kMaxPlainSize + kSealOverhead];
  uint8_t plain[kMaxPlainSize];
  size_t labelSize = strlen(label) + 1;
  size_t sealedSize = 0;
  size_t openedSize = 0;
  // Whatever length the text was padded to when it was sealed: the label, a zero, the text and at least one zero
  bool opened = fromHex(stored, sealed, sizeof(sealed), &sealedSize) &&
                crypto.unseal(purpose, sealed, sealedSize, plain, sizeof(plain), &openedSize) &&
                openedSize > labelSize && sameBytes(plain, label, labelSize) && plain[openedSize - 1] == 0;
  if (opened) {
    const char* text = reinterpret_cast<const char*>(plain) + labelSize;
    size_t length = strlen(text);  // ends inside plain: its last byte is a zero
    opened = length <= maxLength;
    if (opened) {
      memcpy(out, text, length + 1);
    }
  }
  wipe(plain, sizeof(plain));
  return opened;
}

}  // namespace portal
