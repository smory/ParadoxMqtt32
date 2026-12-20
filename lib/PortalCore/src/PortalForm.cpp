#include "PortalForm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace portal {

FieldProblem checkField(const Field& field, const char* value) {
  size_t length = strlen(value);
  if (length == 0) {
    return field.required ? FieldProblem::Missing : FieldProblem::None;
  }
  if (length > field.maxLength) {
    return FieldProblem::TooLong;
  }
  for (size_t i = 0; i < length; i++) {
    // No control characters (line breaks and the like) in any value
    if (static_cast<uint8_t>(value[i]) < 0x20 || value[i] == 0x7F) {
      return FieldProblem::BadCharacter;
    }
  }
  if (field.type == FieldType::Number) {
    if (length > 9) {
      return FieldProblem::OutOfRange;
    }
    for (size_t i = 0; i < length; i++) {
      bool sign = i == 0 && value[i] == '-' && length > 1;
      if (!sign && (value[i] < '0' || value[i] > '9')) {
        return FieldProblem::NotANumber;
      }
    }
    long number = atol(value);
    if (number < field.min || number > field.max) {
      return FieldProblem::OutOfRange;
    }
  }
  return FieldProblem::None;
}

void describeProblem(const Field& field, FieldProblem problem, char* out, size_t outSize) {
  switch (problem) {
    case FieldProblem::Missing:
      snprintf(out, outSize, "%s is needed.", field.label);
      break;
    case FieldProblem::TooLong:
      snprintf(out, outSize, "%s is too long (at most %u characters).", field.label,
               static_cast<unsigned>(field.maxLength));
      break;
    case FieldProblem::NotANumber:
    case FieldProblem::OutOfRange:
      snprintf(out, outSize, "%s must be a number from %ld to %ld.", field.label, field.min, field.max);
      break;
    case FieldProblem::BadCharacter:
      snprintf(out, outSize, "%s has a character that can't be used.", field.label);
      break;
    case FieldProblem::None:
      if (outSize > 0) {
        out[0] = 0;
      }
      break;
  }
}

}  // namespace portal
