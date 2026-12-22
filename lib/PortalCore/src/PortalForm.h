// Form fields of the portal: what a field is and whether a posted value is acceptable.
//
// To add a field type: add it to FieldType, check its values in checkField() and write its HTML in
// writeField() (PortalHtml.cpp).
#ifndef PORTAL_FORM_H
#define PORTAL_FORM_H

#include <stddef.h>
#include <stdint.h>

namespace portal {

enum class FieldType : uint8_t {
  Text,
  Password,      // hidden while typing. The page never carries a saved value (see writeField).
  Number,        // a whole number from min to max
  Checkbox,      // kCheckboxOn or kCheckboxOff. A form posts a ticked box only: a missing one is off.
  Certificates,  // one or more X.509 certificates as PEM text, in a box of several lines
};

extern const char kCheckboxOn[];   // "1"
extern const char kCheckboxOff[];  // "0"

struct Field {
  const char* name;    // name in the form (letters, digits and _ only)
  const char* label;   // shown above the field
  const char* help;    // shown below it; NULL for none
  FieldType type;
  bool required;       // an empty value isn't accepted
  uint16_t maxLength;  // bytes
  long min;            // Number only
  long max;
};

enum class FieldProblem {
  None,
  Missing,
  TooLong,
  NotANumber,
  OutOfRange,
  BadCharacter,
  NotCertificates,  // not PEM certificates
  PrivateKey,       // a private key where a certificate belongs
};

// Check a posted value. An empty value is fine unless the field is required.
FieldProblem checkField(const Field& field, const char* value);

// A sentence for the user: "MQTT port must be a number from 1 to 65535."
void describeProblem(const Field& field, FieldProblem problem, char* out, size_t outSize);

// True for the value of a ticked checkbox.
bool checkboxOn(const char* value);

// True when text is one or more certificates in PEM form and nothing else: each from a line
// "-----BEGIN CERTIFICATE-----" to a line "-----END CERTIFICATE-----", with base64 lines between. Line ends of
// any kind, spaces at the ends of lines and empty lines don't matter. Whether the base64 holds a certificate is
// for the board's crypto library to say.
bool looksLikeCertificates(const char* text);

// Tidy pasted PEM text in place, as browsers and editors leave it: line ends become "\n" (none after the last
// line), and spaces and tabs at the ends of lines and empty lines go. The text never gets longer.
void tidyPem(char* text);

}  // namespace portal

#endif
