// Text that is kept secret on the flash (a login, for example): sealed with the board's key (see Crypto in
// PortalPassword.h) and stored as hex text.
//
// Two things are sealed with the text:
// - a label that says what the text is (a setting's name). A stored value copied into another setting's place
//   doesn't open there, so a password can't be made to show up where a user name is shown.
// - padding up to the longest text allowed. Every stored value of a setting has the same length, so it doesn't
//   show how long the text is.
// The longest text allowed isn't part of what makes a stored value readable: when a later firmware allows longer
// (or shorter) texts, what the earlier one stored still opens, as long as the text fits.
#ifndef SEALED_TEXT_H
#define SEALED_TEXT_H

#include <stddef.h>

#include "PortalPassword.h"

namespace portal {

const size_t kSealedLabelMaxLength = 32;  // bytes
const size_t kSealedTextMaxLength = 128;  // bytes: the largest maxLength

// Length of the stored form of a text of at most maxLength bytes with this label, without the terminating zero.
size_t sealedTextLength(const char* label, size_t maxLength);

// Seal text (at most maxLength bytes). out needs sealedTextLength() + 1 bytes. False when the text or the label
// is too long, out is too small, or the crypto fails.
bool sealText(Crypto& crypto, const char* purpose, const char* label, const char* text, size_t maxLength, char* out,
              size_t outSize);

// Open what sealText() made with the same purpose and label on this board. out needs maxLength + 1 bytes. False
// (and out empty) when stored is something else, was changed, comes from another board, or holds a text longer
// than maxLength (it was sealed when longer texts were allowed).
bool unsealText(Crypto& crypto, const char* purpose, const char* label, const char* stored, size_t maxLength,
                char* out, size_t outSize);

}  // namespace portal

#endif
