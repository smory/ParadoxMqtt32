// The files on the board's flash (a SPIFFS partition): the settings (/config.json), the portal password
// (/portal.json), the users (/users.json), the zone settings, and the caches of what the panel told.
//
// A file among them is replaced only by one that is whole (saveJsonFile()).
#ifndef FLASH_FILES_H
#define FLASH_FILES_H

#include <ArduinoJson.h>

// Save json as the file at path. It is written to tempPath first and read back from there: only a file that
// holds all of it, as JSON, takes the place of the one at path. (Writing alone doesn't tell: the core hands
// the text to the flash when the file is closed, and closing doesn't say whether that worked. On a full
// flash, a file cut short would otherwise replace the good one.) False when it couldn't be saved: the file
// at path is then as it was.
//
// A power cut between removing the old file and renaming the new one leaves only the temporary file, which
// is whole. The reader of the file takes it over at the next start.
bool saveJsonFile(const char* path, const char* tempPath, const JsonDocument& json);

#endif
