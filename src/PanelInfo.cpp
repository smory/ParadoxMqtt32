#include "PanelInfo.h"

#include <FS.h>
#include <SPIFFS.h>

#include "Log.h"

static const char* const kCacheFile = "/panel.json";

static paradox::PanelInfo info;
static bool known = false;
static bool changed = false;

bool panelInfoKnown(){
  return known;
}

const paradox::PanelInfo& panelInfo(){
  return info;
}

// Cache format: {"product":65,"version":4,"revision":146,"build":4}
void loadPanelInfo(){
  if (!SPIFFS.exists(kCacheFile))
  {
    return;
  }
  File file = SPIFFS.open(kCacheFile, "r");
  if (!file)
  {
    return;
  }
  DynamicJsonDocument json(256);
  DeserializationError error = deserializeJson(json, file);
  file.close();
  if (error)
  {
    trc(F("Cached panel info can't be read"));
    return;
  }
  info.productId = json["product"];
  info.version = json["version"];
  info.revision = json["revision"];
  info.build = json["build"];
  known = true;
}

void rememberPanelInfo(const uint8_t* startReply){
  paradox::PanelInfo read;
  paradox::parseStartReply(startReply, read);
  if (known && memcmp(&read, &info, sizeof(read)) == 0)
  {
    return;
  }
  info = read;
  known = true;
  changed = true;

  DynamicJsonDocument json(256);
  json["product"] = info.productId;
  json["version"] = info.version;
  json["revision"] = info.revision;
  json["build"] = info.build;
  File file = SPIFFS.open(kCacheFile, "w");
  if (!file)
  {
    trc(F("Can't write the panel info cache"));
    return;
  }
  serializeJson(json, file);
  file.close();
}

bool takePanelInfoChanged(){
  bool result = changed;
  changed = false;
  return result;
}
