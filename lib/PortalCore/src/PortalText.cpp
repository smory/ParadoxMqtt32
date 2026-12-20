#include "PortalText.h"

#include <string.h>

namespace portal {

void toHex(const uint8_t* data, size_t size, char* out) {
  static const char kDigits[] = "0123456789abcdef";
  for (size_t i = 0; i < size; i++) {
    *out++ = kDigits[data[i] >> 4];
    *out++ = kDigits[data[i] & 0x0F];
  }
  *out = 0;
}

static int hexValue(char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'a' && c <= 'f') {
    return c - 'a' + 10;
  }
  if (c >= 'A' && c <= 'F') {
    return c - 'A' + 10;
  }
  return -1;
}

bool fromHex(const char* hex, uint8_t* out, size_t outSize, size_t* outLength) {
  size_t length = strlen(hex);
  if (length % 2 != 0 || length / 2 > outSize) {
    return false;
  }
  for (size_t i = 0; i < length / 2; i++) {
    int high = hexValue(hex[2 * i]);
    int low = hexValue(hex[2 * i + 1]);
    if (high < 0 || low < 0) {
      return false;
    }
    out[i] = static_cast<uint8_t>(high << 4 | low);
  }
  *outLength = length / 2;
  return true;
}

bool sameBytes(const void* a, const void* b, size_t size) {
  const volatile uint8_t* left = static_cast<const volatile uint8_t*>(a);
  const volatile uint8_t* right = static_cast<const volatile uint8_t*>(b);
  volatile uint8_t difference = 0;
  for (size_t i = 0; i < size; i++) {
    difference = difference | (left[i] ^ right[i]);
  }
  return difference == 0;
}

void wipe(void* data, size_t size) {
  volatile uint8_t* bytes = static_cast<volatile uint8_t*>(data);
  while (size-- > 0) {
    *bytes++ = 0;
  }
}

size_t characterCount(const char* text) {
  size_t count = 0;
  for (; *text != 0; text++) {
    // Bytes 10xxxxxx continue a character, every other byte starts one
    if ((static_cast<uint8_t>(*text) & 0xC0) != 0x80) {
      count++;
    }
  }
  return count;
}

}  // namespace portal
