#include "FlashFiles.h"

#include <FS.h>
#include <SPIFFS.h>

#include "Log.h"

// True when the file holds `size` bytes that read as JSON from its first to its last.
static bool holdsJson(const char* path, size_t size){
  File file = SPIFFS.open(path, "r");
  if (!file)
  {
    return false;
  }
  bool whole = file.size() == size;
  if (whole)
  {
    // A filter that keeps nothing: the text is read to its end and checked, and takes no memory
    JsonDocument nothing;
    JsonDocument filter;
    whole = !deserializeJson(nothing, file, DeserializationOption::Filter(filter));
  }
  file.close();
  return whole;
}

bool saveJsonFile(const char* path, const char* tempPath, const JsonDocument& json){
  size_t size = measureJson(json);
  File file = SPIFFS.open(tempPath, "w");
  if (!file)
  {
    return false;
  }
  size_t written = serializeJson(json, file);
  file.close();
  if (size == 0 || written != size || !holdsJson(tempPath, size))
  {
    SPIFFS.remove(tempPath);
    return false;
  }
  // From here on the new file is the saved one: should the rename fail, the next start picks up the
  // temporary file.
  SPIFFS.remove(path);
  if (!SPIFFS.rename(tempPath, path))
  {
    trc("Can't rename " + String(tempPath));
  }
  return true;
}
