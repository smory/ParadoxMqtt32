// Text from the panel: labels use Paradox's own 8-bit character set, not UTF-8.
#ifndef PARADOX_TEXT_H
#define PARADOX_TEXT_H

#include <stddef.h>
#include <stdint.h>

namespace paradox {

// Longest UTF-8 result of a 16-byte label (every character can take 2 bytes), plus the terminator.
const size_t kLabelUtf8Size = 16 * 2 + 1;

// Convert a fixed-length label to UTF-8 in out (always terminated), trimmed of spaces at both ends.
// Characters 0x80-0xFF use the "paradox-en" table of Paradox Alarm Interface
// (paradox/lib/encodings/charmaps/en.py); control characters become spaces. Returns the length.
size_t labelToUtf8(const uint8_t* label, size_t length, char* out, size_t outSize);

}  // namespace paradox

#endif
