#include "PortalAuth.h"

#include <FS.h>
#include <SPIFFS.h>

#include <PortalPassword.h>
#include <PortalText.h>

#include "DeviceCrypto.h"
#include "Log.h"
#include "main.h"

// {"password":"<sealed hash as hex>"}
static const char* const kFile = "/portal.json";
// A save writes this file first and renames it, so a power cut during a save leaves the old password or the new
// one, never a damaged file (which would lock the portal for good). For that, the temporary file takes the
// place of the password file only when it is whole: see readPasswordFile().
static const char* const kTempFile = "/portal.tmp";

static const portal::SessionLimits kLimits = {
  PortalUnlockSeconds * 1000UL,
  PortalUnlockMaxSeconds * 1000UL,
  PortalFreeAttempts,
  PortalFirstWaitSeconds * 1000UL,
  PortalMaxWaitSeconds * 1000UL,
};

static portal::Session session(kLimits);
static char storedPassword[portal::kStoredPasswordLength + 1] = "";
static portal::PasswordState state = portal::PasswordState::NotSet;

// Read the stored password out of a password file into stored (as large as storedPassword). False when the file
// isn't whole: it can't be opened or parsed, or doesn't hold a stored password of the right length. stored is
// then as it was.
static bool readPasswordFile(const char* path, char* stored, size_t storedSize){
  File file = SPIFFS.open(path, "r");
  if (!file)
  {
    return false;
  }
  JsonDocument json;
  DeserializationError error = deserializeJson(json, file);
  file.close();
  const char* value = json["password"];
  if (error || value == NULL || strlen(value) != portal::kStoredPasswordLength)
  {
    return false;
  }
  strlcpy(stored, value, storedSize);
  return true;
}

void portalAuthBegin(){
  if (!SPIFFS.exists(kFile) && SPIFFS.exists(kTempFile))
  {
    // A save was interrupted. After the old file was removed, the temporary file is whole and holds the new
    // password. But while the very first password was being saved there was no old file either, and the
    // temporary file may be empty or cut off: that save never happened, so there is still no password. Taken
    // over as it is, such a file would lock the portal for good.
    char whole[sizeof(storedPassword)];
    if (readPasswordFile(kTempFile, whole, sizeof(whole)))
    {
      SPIFFS.rename(kTempFile, kFile);
    }
    else
    {
      trc(F("An unfinished portal password file is removed"));
      SPIFFS.remove(kTempFile);
    }
  }
  if (!SPIFFS.exists(kFile))
  {
    state = portal::PasswordState::NotSet;
    return;
  }

  // A file that can't be read doesn't mean "no password": the portal stays locked
  state = portal::PasswordState::Unreadable;
  if (!readPasswordFile(kFile, storedPassword, sizeof(storedPassword)))
  {
    trc(F("The portal password file can't be read"));
    return;
  }
  if (deviceCryptoWorks() && portal::storedPasswordReadable(deviceCrypto(), storedPassword))
  {
    state = portal::PasswordState::Set;
  }
}

portal::PasswordState portalPasswordState(){
  return state;
}

portal::Session& portalSession(){
  return session;
}

PasswordResult checkPortalPassword(const char* password){
  if (!deviceCryptoWorks() || state == portal::PasswordState::Unreadable)
  {
    return PasswordResult::Unavailable;
  }
  uint32_t now = millis();
  if (session.loginWaitMs(now) > 0)
  {
    return PasswordResult::Wait;
  }
  bool right;
  if (state == portal::PasswordState::NotSet)
  {
    right = password[0] == 0;
  }
  else
  {
    right = portal::checkPassword(deviceCrypto(), storedPassword, password) == portal::PasswordCheck::Match;
  }
  if (!right)
  {
    session.loginFailed(millis());
    return PasswordResult::Wrong;
  }
  return PasswordResult::Right;
}

PasswordResult unlockPortal(const char* password, bool encrypted){
  PasswordResult result = checkPortalPassword(password);
  if (result == PasswordResult::Right)
  {
    uint8_t random[2 * portal::kTokenBytes];
    deviceCrypto().random(random, sizeof(random));
    session.unlock(random, millis(), encrypted);
    portal::wipe(random, sizeof(random));
  }
  return result;
}

bool setPortalPassword(const char* password){
  char stored[sizeof(storedPassword)];
  if (!deviceCryptoWorks() ||
      !portal::makeStoredPassword(deviceCrypto(), password, passwordHashRounds(), stored, sizeof(stored)))
  {
    return false;
  }

  JsonDocument json;
  json["password"] = (const char*)stored;
  File file = SPIFFS.open(kTempFile, "w");
  if (!file)
  {
    trc(F("Can't write the portal password file"));
    return false;
  }
  size_t written = serializeJson(json, file);
  file.close();
  // Also a file that is cut short (the flash is full, a write failed): renamed, it would replace the password
  // that works by one that can't be read, and lock the portal for good
  if (written == 0 || written != measureJson(json))
  {
    trc(F("Can't write the portal password file"));
    SPIFFS.remove(kTempFile);
    return false;
  }
  // From here on the new password is the saved one: should the rename fail, the next start picks up the
  // temporary file.
  SPIFFS.remove(kFile);
  if (!SPIFFS.rename(kTempFile, kFile))
  {
    trc(F("Can't rename the portal password file"));
  }
  strlcpy(storedPassword, stored, sizeof(storedPassword));
  state = portal::PasswordState::Set;
  return true;
}
