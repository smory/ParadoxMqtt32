// Panel model and firmware, from the panel's reply to the start frame (0x5F) at every login.
#ifndef PARADOX_PANEL_H
#define PARADOX_PANEL_H

#include <stddef.h>
#include <stdint.h>

namespace paradox {

struct PanelInfo {
  uint8_t productId;  // byte 4
  uint8_t version;    // byte 5
  uint8_t revision;   // byte 6, shown as hex digits: 0x92 is "92"
  uint8_t build;      // byte 7
};

void parseStartReply(const uint8_t* frame, PanelInfo& out);

// Model name for a product ID ("MG5050"), or NULL when unknown (product IDs from Paradox Alarm Interface).
const char* panelModelName(uint8_t productId);

// Firmware as the keypad shows it, with the build: "4.92 (build 4)".
void formatPanelFirmware(const PanelInfo& info, char* out, size_t outSize);

}  // namespace paradox

#endif
