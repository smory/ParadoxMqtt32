#include "ParadoxPanel.h"

#include <stdio.h>

namespace paradox {

void parseStartReply(const uint8_t* frame, PanelInfo& out) {
  out.productId = frame[4];
  out.version = frame[5];
  out.revision = frame[6];
  out.build = frame[7];
}

const char* panelModelName(uint8_t productId) {
  switch (productId) {
    case 0: return "Digiplex v13";
    case 1: return "Digiplex v2";
    case 2: return "Digiplex NE";
    case 3: return "EVO48";
    case 4: return "EVO96";
    case 5: return "EVO192";
    case 7: return "EVOHD";
    case 8: return "EVOHD+";
    case 21: return "SP5500";
    case 22: return "SP6000";
    case 23: return "SP7000";
    case 26: return "SP4000";
    case 27: return "SP65";
    case 28: return "SP5500+";
    case 29: return "SP6000+";
    case 30: return "SP7000+";
    case 64: return "MG5000";
    case 65: return "MG5050";
    case 66: return "MG5075";
    case 67: return "MG5050+";
    case 100: return "MG6250";
    default: return NULL;
  }
}

void formatPanelFirmware(const PanelInfo& info, char* out, size_t outSize) {
  snprintf(out, outSize, "%X.%02X (build %u)", info.version, info.revision, info.build);
}

}  // namespace paradox
