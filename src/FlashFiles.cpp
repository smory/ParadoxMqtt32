#include "FlashFiles.h"

#include <FS.h>
#include <SPIFFS.h>
#include <nvs.h>

#include "Log.h"

// That this board had a file system once (NVS). In the namespace of the board's secret, under its own key.
static const char kNamespace[] = "bridge";
static const char kHadFilesKey[] = "had_files";

static bool available = false;

enum class HadFiles {
  Yes,
  No,       // NVS says that there is no such entry: a new board, or one whose flash was erased
  Unknown,  // NVS couldn't be asked. Counts as yes: nothing is made new on a guess.
};

static HadFiles hadFiles(){
  nvs_handle_t store;
  if (nvs_open(kNamespace, NVS_READWRITE, &store) != ESP_OK)
  {
    return HadFiles::Unknown;
  }
  uint8_t value = 0;
  esp_err_t read = nvs_get_u8(store, kHadFilesKey, &value);
  nvs_close(store);
  if (read == ESP_ERR_NVS_NOT_FOUND)
  {
    return HadFiles::No;
  }
  return read == ESP_OK ? HadFiles::Yes : HadFiles::Unknown;
}

static void rememberFiles(){
  nvs_handle_t store;
  if (nvs_open(kNamespace, NVS_READWRITE, &store) != ESP_OK)
  {
    return;
  }
  if (nvs_set_u8(store, kHadFilesKey, 1) != ESP_OK || nvs_commit(store) != ESP_OK)
  {
    trc(F("Can't note that the board has a file system"));
  }
  nvs_close(store);
}

bool mountFlashFiles(){
  available = SPIFFS.begin(false);
  if (available)
  {
    // Also the first start of this firmware on a board that an earlier one set up
    if (hadFiles() == HadFiles::No)
    {
      rememberFiles();
    }
    return true;
  }
  if (hadFiles() != HadFiles::No)
  {
    trc(F("The file system doesn't mount. It is left as it is: no settings, portal password or users at this start"));
    return false;
  }
  trc(F("No file system yet: making one"));
  available = SPIFFS.begin(true);
  if (available)
  {
    rememberFiles();
  }
  return available;
}

bool flashFilesAvailable(){
  return available;
}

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
