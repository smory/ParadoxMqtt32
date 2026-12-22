#include "PortalForm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace portal {

const char kCheckboxOn[] = "1";
const char kCheckboxOff[] = "0";

// A block of PEM text runs from "-----BEGIN <label>-----" to "-----END <label>-----"
static const char kPemBegin[] = "-----BEGIN ";
static const char kPemEnd[] = "-----END ";
static const char kPemDashes[] = "-----";
static const char kLabelCertificate[] = "CERTIFICATE";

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

static bool textIs(const char* text, size_t length, const char* expected) {
  return length == strlen(expected) && memcmp(text, expected, length) == 0;
}

// True when line is `prefix`, a label and five dashes: label gets what is between.
static bool boundaryLine(const char* line, size_t length, const char* prefix, const char*& label,
                         size_t& labelLength) {
  size_t prefixLength = strlen(prefix);
  size_t dashes = strlen(kPemDashes);
  if (length <= prefixLength + dashes || memcmp(line, prefix, prefixLength) != 0 ||
      memcmp(line + length - dashes, kPemDashes, dashes) != 0) {
    return false;
  }
  label = line + prefixLength;
  labelLength = length - prefixLength - dashes;
  return true;
}

// Called for every block of PEM text. headers: the block starts with header lines ("Proc-Type: 4,ENCRYPTED"),
// as an encrypted key in the old form does. False ends the walk.
typedef bool (*PemBlockVisitor)(void* context, const char* label, size_t labelLength, bool headers);

// Walk through PEM text block by block. False when text isn't blocks of PEM and nothing else, when it has no
// block at all, or when the visitor said so.
static bool walkPem(const char* text, PemBlockVisitor visit, void* context) {
  const char* at = text;
  const char* line;
  size_t length;
  const char* label = NULL;
  size_t labelLength = 0;
  size_t blocks = 0;
  size_t bodyLines = 0;
  bool headers = false;
  bool inside = false;
  while (nextLine(at, line, length)) {
    if (length == 0) {
      continue;
    }
    if (!inside) {
      if (!boundaryLine(line, length, kPemBegin, label, labelLength)) {
        return false;
      }
      inside = true;
      headers = false;
      bodyLines = 0;
      continue;
    }
    const char* endLabel;
    size_t endLabelLength;
    if (boundaryLine(line, length, kPemEnd, endLabel, endLabelLength)) {
      if (bodyLines == 0 || endLabelLength != labelLength || memcmp(endLabel, label, labelLength) != 0 ||
          !visit(context, label, labelLength, headers)) {
        return false;
      }
      inside = false;
      blocks++;
      continue;
    }
    if (bodyLines == 0 && memchr(line, ':', length) != NULL) {
      headers = true;  // "Name: value", before the base64
      continue;
    }
    for (size_t i = 0; i < length; i++) {
      if (!isBase64(line[i])) {
        return false;
      }
    }
    bodyLines++;
  }
  return !inside && blocks > 0;
}

static bool certificateBlock(void* context, const char* label, size_t labelLength, bool headers) {
  return !headers && textIs(label, labelLength, kLabelCertificate);
}

bool looksLikeCertificates(const char* text) {
  return walkPem(text, certificateBlock, NULL);
}

namespace {
struct KeyBlocks {
  size_t keys;
  KeyTextProblem problem;
};
}  // namespace

static bool keyBlock(void* context, const char* label, size_t labelLength, bool headers) {
  KeyBlocks& found = *static_cast<KeyBlocks*>(context);
  if (textIs(label, labelLength, "EC PARAMETERS")) {
    return true;
  }
  if (textIs(label, labelLength, kLabelCertificate)) {
    found.problem = KeyTextProblem::Certificate;
    return false;
  }
  if (textIs(label, labelLength, "ENCRYPTED PRIVATE KEY")) {
    found.problem = KeyTextProblem::Encrypted;
    return false;
  }
  if (!textIs(label, labelLength, "PRIVATE KEY") && !textIs(label, labelLength, "RSA PRIVATE KEY") &&
      !textIs(label, labelLength, "EC PRIVATE KEY")) {
    return false;
  }
  if (headers) {
    found.problem = KeyTextProblem::Encrypted;
    return false;
  }
  found.keys++;
  return true;
}

KeyTextProblem checkPrivateKeyText(const char* text) {
  KeyBlocks found = {0, KeyTextProblem::NotAKey};
  if (!walkPem(text, keyBlock, &found)) {
    return found.problem;
  }
  if (found.keys == 0) {
    return KeyTextProblem::NotAKey;
  }
  return found.keys == 1 ? KeyTextProblem::None : KeyTextProblem::SeveralKeys;
}

void keepPrivateKeyBlock(char* text) {
  const char* at = text;
  const char* line;
  size_t length;
  const char* label;
  size_t labelLength;
  const char* begin = NULL;
  const char* end = NULL;
  while (end == NULL && nextLine(at, line, length)) {
    static const char kKeyLabelEnd[] = "PRIVATE KEY";
    bool boundary = boundaryLine(line, length, begin == NULL ? kPemBegin : kPemEnd, label, labelLength);
    if (!boundary || labelLength < strlen(kKeyLabelEnd) ||
        memcmp(label + labelLength - strlen(kKeyLabelEnd), kKeyLabelEnd, strlen(kKeyLabelEnd)) != 0) {
      continue;
    }
    if (begin == NULL) {
      begin = line;
    } else {
      end = line + length;
    }
  }
  if (begin == NULL || end == NULL) {
    return;
  }
  size_t size = static_cast<size_t>(end - begin);
  memmove(text, begin, size);
  text[size] = 0;
}

const char* keyTextProblemText(KeyTextProblem problem) {
  switch (problem) {
    case KeyTextProblem::NotAKey:
      return "The private key must be PEM text, from its BEGIN ... PRIVATE KEY line to its END ... PRIVATE KEY "
             "line.";
    case KeyTextProblem::Encrypted:
      return "The private key is protected by a passphrase. Paste it without one (openssl pkey -in key.pem).";
    case KeyTextProblem::Certificate:
      return "The private key field got a certificate. Paste the key that belongs to the certificate.";
    case KeyTextProblem::SeveralKeys:
      return "The private key field holds more than one key. Paste only the certificate's own.";
    case KeyTextProblem::None:
      break;
  }
  return NULL;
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
