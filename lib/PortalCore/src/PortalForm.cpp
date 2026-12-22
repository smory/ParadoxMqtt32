#include "PortalForm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace portal {

const char kCheckboxOn[] = "1";
const char kCheckboxOff[] = "0";

static const char kPemBegin[] = "-----BEGIN CERTIFICATE-----";
static const char kPemEnd[] = "-----END CERTIFICATE-----";

bool checkboxOn(const char* value) {
  return value != NULL && strcmp(value, kCheckboxOn) == 0;
}

static bool isLineSpace(char c) {
  return c == ' ' || c == '\t' || c == '\r';
}

static bool isBase64(char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '+' || c == '/' ||
         c == '=';
}

// The next line of text, without its line end and without spaces at its ends. False at the end of the text.
static bool nextLine(const char*& at, const char*& line, size_t& length) {
  if (*at == 0) {
    return false;
  }
  const char* end = strchr(at, '\n');
  const char* next = end != NULL ? end + 1 : at + strlen(at);
  if (end == NULL) {
    end = next;
  }
  while (at < end && isLineSpace(*at)) {
    at++;
  }
  while (end > at && isLineSpace(end[-1])) {
    end--;
  }
  line = at;
  length = static_cast<size_t>(end - at);
  at = next;
  return true;
}

static bool lineIs(const char* line, size_t length, const char* text) {
  return length == strlen(text) && memcmp(line, text, length) == 0;
}

bool looksLikeCertificates(const char* text) {
  const char* at = text;
  const char* line;
  size_t length;
  size_t certificates = 0;
  size_t bodyLines = 0;
  bool inside = false;
  while (nextLine(at, line, length)) {
    if (length == 0) {
      continue;
    }
    if (!inside) {
      if (!lineIs(line, length, kPemBegin)) {
        return false;
      }
      inside = true;
      bodyLines = 0;
    } else if (lineIs(line, length, kPemEnd)) {
      if (bodyLines == 0) {
        return false;
      }
      inside = false;
      certificates++;
    } else {
      for (size_t i = 0; i < length; i++) {
        if (!isBase64(line[i])) {
          return false;
        }
      }
      bodyLines++;
    }
  }
  return !inside && certificates > 0;
}

void tidyPem(char* text) {
  const char* at = text;
  const char* line;
  size_t length;
  char* out = text;
  while (nextLine(at, line, length)) {
    if (length == 0) {
      continue;
    }
    if (out != text) {
      *out++ = '\n';
    }
    // Never ahead of what is still to be read: the result is no longer than the text
    memmove(out, line, length);
    out += length;
  }
  *out = 0;
}

static FieldProblem checkCertificates(const Field& field, const char* value, size_t length) {
  if (length > field.maxLength) {
    return FieldProblem::TooLong;
  }
  if (strstr(value, "PRIVATE KEY-----") != NULL) {
    return FieldProblem::PrivateKey;
  }
  return looksLikeCertificates(value) ? FieldProblem::None : FieldProblem::NotCertificates;
}

FieldProblem checkField(const Field& field, const char* value) {
  size_t length = strlen(value);
  if (field.type == FieldType::Checkbox) {
    // A box that isn't ticked posts nothing, so a missing value is "off"
    bool known = length == 0 || strcmp(value, kCheckboxOn) == 0 || strcmp(value, kCheckboxOff) == 0;
    return known ? FieldProblem::None : FieldProblem::BadCharacter;
  }
  if (length == 0) {
    return field.required ? FieldProblem::Missing : FieldProblem::None;
  }
  if (field.type == FieldType::Certificates) {
    return checkCertificates(field, value, length);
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
    case FieldProblem::NotCertificates:
      snprintf(out, outSize, "%s must be PEM text: every certificate from its BEGIN CERTIFICATE line to its END "
                             "CERTIFICATE line.",
               field.label);
      break;
    case FieldProblem::PrivateKey:
      snprintf(out, outSize, "%s got a private key. A key stays on the broker: paste the certificate.", field.label);
      break;
    case FieldProblem::None:
      if (outSize > 0) {
        out[0] = 0;
      }
      break;
  }
}

}  // namespace portal
