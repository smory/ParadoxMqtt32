#include "ZoneLabels.h"

#include <stdint.h>
#include <string.h>

namespace zonecore {

namespace {

bool validZone(int zone) {
  return zone >= 1 && zone <= paradox::kZoneCount;
}

// How much of text fits into max bytes without cutting a UTF-8 character in two.
size_t lengthThatFits(const char* text, size_t max) {
  size_t length = strlen(text);
  if (length <= max) {
    return length;
  }
  size_t cut = max;
  // text[cut] is the first byte left out: while it continues a character, that character goes as a whole
  while (cut > 0 && (static_cast<uint8_t>(text[cut]) & 0xC0) == 0x80) {
    cut--;
  }
  return cut;
}

}  // namespace

void clearLabels(Labels& labels) {
  memset(labels.text, 0, sizeof(labels.text));
}

const char* labelOf(const Labels& labels, int zone) {
  return validZone(zone) ? labels.text[zone - 1] : "";
}

bool learnLabel(Labels& labels, int zone, const char* label) {
  if (!validZone(zone) || label == NULL || label[0] == 0) {
    return false;
  }
  char* known = labels.text[zone - 1];
  size_t length = lengthThatFits(label, paradox::kLabelUtf8Size - 1);
  if (strlen(known) == length && memcmp(known, label, length) == 0) {
    return false;
  }
  memcpy(known, label, length);
  known[length] = 0;
  return true;
}

void labelsToJson(const Labels& labels, JsonDocument& json) {
  JsonArray list = json["labels"].to<JsonArray>();
  for (int i = 0; i < paradox::kZoneCount; i++) {
    if (labels.text[i][0] == 0) {
      continue;
    }
    JsonArray entry = list.add<JsonArray>();
    entry.add(i + 1);
    entry.add(static_cast<const char*>(labels.text[i]));
  }
}

void labelsFromJson(JsonVariantConst json, Labels& labels) {
  clearLabels(labels);
  for (JsonArrayConst entry : json["labels"].as<JsonArrayConst>()) {
    learnLabel(labels, entry[0].as<int>(), entry[1].as<const char*>());
  }
}

}  // namespace zonecore
