// The files on the board's flash (a SPIFFS partition): the settings (/config.json), the portal password
// (/portal.json), the users (/users.json), the zone settings, and the caches of what the panel told.
//
// Two things here are about not losing them:
//
// - A file system that doesn't mount is made new only on a board that never had one: a new board, or one
//   whose whole flash was erased. On a board that was set up, a mount that fails (a damaged partition, a
//   bad read at one start) leaves the partition alone. Made new, the file system would be empty, and empty
//   means "no portal password set" and "commands with a panel code allowed": anyone on the network could
//   then take the portal. Instead nothing is available for that start (flashFilesAvailable()): the portal
//   stays locked, no command runs, and the next start tries the mount again. That the board had a file
//   system is kept in NVS, which a firmware update leaves alone and an erase of the flash removes.
//
// - A file is replaced only by one that is whole (saveJsonFile()).
#ifndef FLASH_FILES_H
#define FLASH_FILES_H

#include <ArduinoJson.h>

// Mount the file system, as described above. Call once at start, before anything reads a file. False when
// it isn't available.
bool mountFlashFiles();

// False when the file system didn't mount at this start. What the files hold is then not known, which is
// not the same as "nothing is saved": whoever reads a file that decides about access has to ask this.
bool flashFilesAvailable();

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
