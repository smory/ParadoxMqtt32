// The zone labels the bridge has seen. The panel sends a zone's label with each of the zone's events; the bridge
// remembers the last one of every zone and keeps them in /zonelabels.json (src/ZoneState), so they are known
// after a restart too, before the zone has sent its next event.
#ifndef ZONE_LABELS_H
#define ZONE_LABELS_H

#include <stddef.h>

#include <ArduinoJson.h>
#include <ParadoxStatus.h>  // paradox::kZoneCount
#include <ParadoxText.h>    // paradox::kLabelUtf8Size

namespace zonecore {

struct Labels {
  // By zone number - 1, as UTF-8; "" for a zone whose label isn't known
  char text[paradox::kZoneCount][paradox::kLabelUtf8Size];
};

// Forget every label.
void clearLabels(Labels& labels);

// The zone's label; "" when it isn't known or there is no such zone.
const char* labelOf(const Labels& labels, int zone);

// Remember the zone's label (UTF-8, already trimmed). True when that changed what is remembered: then it is worth
// saving. An empty label is ignored (an event without one doesn't mean the zone lost its label), and so is a zone
// that doesn't exist. A label that is too long is cut at a character.
bool learnLabel(Labels& labels, int zone, const char* label);

// As JSON: {"labels":[[3,"<zone label>"],[7,"<zone label>"]]}, the zones with a known label only.
void labelsToJson(const Labels& labels, JsonDocument& json);

// Replace the labels with those in the JSON.
void labelsFromJson(JsonVariantConst json, Labels& labels);

}  // namespace zonecore

#endif
