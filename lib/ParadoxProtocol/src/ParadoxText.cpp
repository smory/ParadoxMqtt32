#include "ParadoxText.h"

#include <string.h>

namespace paradox {

// Characters 0x80-0xFF. Unused codes are spaces.
static const char* const kCharsHigh[128] = {
  "Û", "Ù", "Ú", "Ü", "û", "ù", "ú", "Ô", // 0x80
  "Ò", "Ó", "°", "ô", "ò", "ó", "ö", "¿", // 0x88
  "Ê", "È", "É", "Ë", "ê", "è", "é", "ë", // 0x90
  "Å", "Ä", "å", "â", "à", "á", "ä", "ª", // 0x98
  "ª", "î", "ì", "í", "ï", "¡", "Ñ", "ñ", // 0xA0
  "Ñ", " ", " ", " ", " ", " ", " ", "Æ", // 0xA8
  "§", "±", " ", " ", " ", " ", "", "£", // 0xB0
  " ", " ", " ", " ", "¶", "½", " ", "¼", // 0xB8
  "ø", " ", "Ð", "ß", "ç", "®", " ", " ", // 0xC0
  "µ", "ø", "ÿ", "Ã", "¢", "ã", "Õ", "õ", // 0xC8
  "·", "¨", "°", " ", "´", "~", "÷", "«", // 0xD0
  "»", " ", "\\", "×", "®", "©", " ", " ", // 0xD8
  " ", " ", " ", " ", " ", " ", " ", " ", // 0xE0
  " ", " ", " ", " ", " ", " ", " ", " ", // 0xE8
  " ", " ", " ", " ", " ", " ", " ", " ", // 0xF0
  " ", " ", " ", " ", " ", " ", " ", " ", // 0xF8
};

size_t labelToUtf8(const uint8_t* label, size_t length, char* out, size_t outSize) {
  if (outSize == 0) {
    return 0;
  }
  size_t n = 0;
  for (size_t i = 0; i < length; i++) {
    uint8_t c = label[i];
    char single[2] = {(char)c, 0};
    const char* piece = single;
    if (c >= 0x80) {
      piece = kCharsHigh[c - 0x80];
    } else if (c < 0x20 || c == 0x7F) {
      piece = " ";
    }
    size_t pieceLength = strlen(piece);
    if (n + pieceLength >= outSize) {
      break;
    }
    memcpy(out + n, piece, pieceLength);
    n += pieceLength;
  }
  out[n] = 0;

  // Trim spaces at both ends
  while (n > 0 && out[n - 1] == ' ') {
    out[--n] = 0;
  }
  size_t start = 0;
  while (start < n && out[start] == ' ') {
    start++;
  }
  if (start > 0) {
    memmove(out, out + start, n - start + 1);
    n -= start;
  }
  return n;
}

}  // namespace paradox
