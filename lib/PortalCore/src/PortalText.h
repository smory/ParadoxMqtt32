// Small helpers for the portal: hex text, comparing secrets and clearing them.
#ifndef PORTAL_TEXT_H
#define PORTAL_TEXT_H

#include <stddef.h>
#include <stdint.h>

namespace portal {

// Bytes as lower-case hex. out needs 2 * size + 1 bytes.
void toHex(const uint8_t* data, size_t size, char* out);

// Hex back to bytes. False when hex has an odd length, another character, or more bytes than outSize.
bool fromHex(const char* hex, uint8_t* out, size_t outSize, size_t* outLength);

// Compare two blocks in a time that doesn't depend on where they differ, so a response time tells nothing about
// how much of a secret was right.
bool sameBytes(const void* a, const void* b, size_t size);

// Clear memory that held a secret. Unlike memset(), the compiler can't drop it when the memory isn't read again.
void wipe(void* data, size_t size);

// Number of characters in UTF-8 text ("heslo" and "hesło" are both 5).
size_t characterCount(const char* text);

}  // namespace portal

#endif
