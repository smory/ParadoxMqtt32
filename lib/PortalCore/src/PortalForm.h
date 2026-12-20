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
  Password,  // hidden while typing. The page never carries a saved value (see writeField).
  Number,    // a whole number from min to max
};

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

enum class FieldProblem { None, Missing, TooLong, NotANumber, OutOfRange, BadCharacter };

// Check a posted value. An empty value is fine unless the field is required.
FieldProblem checkField(const Field& field, const char* value);

// A sentence for the user: "MQTT port must be a number from 1 to 65535."
void describeProblem(const Field& field, FieldProblem problem, char* out, size_t outSize);

}  // namespace portal

#endif
