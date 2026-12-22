#include "BridgeUsers.h"

#include <FS.h>
#include <SPIFFS.h>
#include <esp_timer.h>
#include <nvs.h>
#include <time.h>

#include <UserTotp.h>

#include "DeviceCrypto.h"
#include "Log.h"
#include "main.h"

static const char* const kFile = "/users.json";
// A save writes this file first and renames it, so a power cut during a save leaves the old users or the new
// ones, never half a file
static const char* const kTempFile = "/users.tmp";

// Where the newest used time step is kept (NVS). Its own namespace: the board's secret is in another one.
static const char kStateNamespace[] = "users";
static const char kUsedStepKey[] = "used_step";

static const usercore::OtpLimits kLimits = {
  UserOtpStepsBack, UserOtpStepsAhead, UserOtpAttempts, UserOtpAttemptWindowSeconds, UserLockSeconds,
};

static usercore::Users users;
static bool fileUnreadable = false;
static bool otpWorks = false;       // the one-time codes compute as the RFC says
static bool usedStepKnown = false;  // the newest used step could be read at start

namespace {

class FlashUsedSteps : public usercore::UsedSteps {
 public:
  bool keep(uint32_t step) override {
    nvs_handle_t store;
    if (nvs_open(kStateNamespace, NVS_READWRITE, &store) != ESP_OK)
    {
      return false;
    }
    bool kept = nvs_set_u32(store, kUsedStepKey, step) == ESP_OK && nvs_commit(store) == ESP_OK;
    nvs_close(store);
    return kept;
  }
};

}  // namespace

// The newest used step from the flash; 0 when none was ever kept. False when it is there but can't be read:
// then it isn't known which codes were used, and none is accepted (see userCommandsProblem()). NVS is asked
// directly, as for the board's secret: the core's Preferences answers "nothing there" for every error.
static bool readUsedStep(uint32_t* step){
  nvs_handle_t store;
  if (nvs_open(kStateNamespace, NVS_READWRITE, &store) != ESP_OK)
  {
    return false;
  }
  esp_err_t read = nvs_get_u32(store, kUsedStepKey, step);
  nvs_close(store);
  if (read == ESP_ERR_NVS_NOT_FOUND)
  {
    *step = 0;
    return true;
  }
  return read == ESP_OK;
}

static bool readUsersFile(const char* path, JsonDocument& json){
  File file = SPIFFS.open(path, "r");
  if (!file)
  {
    return false;
  }
  DeserializationError error = deserializeJson(json, file);
  file.close();
  return !error && json.is<JsonObjectConst>();
}

void loadUsers(){
  otpWorks = usercore::otpSelfTest();
  uint32_t usedStep = 0;
  usedStepKnown = readUsedStep(&usedStep);
  if (!otpWorks || !usedStepKnown)
  {
    trc(F("One-time codes can't be checked"));
  }
  // Before anything else, and whatever becomes of the file: users that are added later start from it too. A
  // board whose users file is gone or can't be read (but whose NVS still knows the step) would otherwise take
  // codes from before that step as new, and then write the older step over the newer one.
  users.setUsedStep(usedStep);

  JsonDocument json;
  if (!SPIFFS.exists(kFile) && SPIFFS.exists(kTempFile))
  {
    // A save was interrupted. After the old file was removed, the temporary file is whole and holds the new
    // users. But while the very first save was running there was no old file either, and the temporary file
    // may be cut off: that save never happened. Taken over, such a file would count as users that can't be
    // read, and stop every command.
    if (readUsersFile(kTempFile, json))
    {
      SPIFFS.rename(kTempFile, kFile);
    }
    else
    {
      trc(F("An unfinished users file is removed"));
      SPIFFS.remove(kTempFile);
    }
    json.clear();
  }
  if (!SPIFFS.exists(kFile))
  {
    trc(F("No saved users"));
    return;  // none, and commands with a panel code run: as before the bridge had users
  }
  if (!readUsersFile(kFile, json))
  {
    // Not "no users, panel codes allowed": whoever switched those off would have them back without knowing
    trc(F("The saved users can't be read"));
    fileUnreadable = true;
    users.setPanelCodes(false);
    return;
  }
  users.fromJson(json, deviceCrypto());  // every user starts from the used step set above
  trc(F("Saved users loaded"));
}

const usercore::Users& bridgeUsers(){
  return users;
}

bool saveUsers(const usercore::Users& next){
  JsonDocument json;
  next.toJson(json);

  File file = SPIFFS.open(kTempFile, "w");
  if (!file)
  {
    trc(F("Can't write the users"));
    return false;
  }
  size_t written = serializeJson(json, file);
  file.close();
  if (written == 0 || written != measureJson(json))
  {
    trc(F("Can't write the users"));
    SPIFFS.remove(kTempFile);
    return false;
  }
  // From here on the new users are the saved ones: should the rename fail, the next start picks up the
  // temporary file.
  SPIFFS.remove(kFile);
  if (!SPIFFS.rename(kTempFile, kFile))
  {
    trc(F("Can't rename the users file"));
  }
  users = next;
  fileUnreadable = false;
  return true;
}

bool usersFileUnreadable(){
  return fileUnreadable;
}

size_t unreadableUserCount(){
  size_t count = 0;
  for (size_t i = 0; i < users.count(); i++)
  {
    if (!users.at(i).readable)
    {
      count++;
    }
  }
  return count;
}

bool panelCodeCommandsAllowed(){
  return users.panelCodes();
}

const char* userCommandsProblem(){
  if (!deviceCryptoWorks() || !otpWorks)
  {
    return "the bridge can't check one-time codes at this start (restart it)";
  }
  if (!usedStepKnown)
  {
    return "the bridge can't tell which one-time codes were used (restart it)";
  }
  if (time(NULL) < ClockSetAfter)
  {
    return "the bridge has no time yet";
  }
  return NULL;
}

uint32_t bridgeUptimeSeconds(){
  return (uint32_t)(esp_timer_get_time() / 1000000);
}

usercore::OtpAnswer checkUserOtp(const char* name, const char* otp, uint8_t command){
  FlashUsedSteps used;
  return users.checkOtp(deviceCrypto(), used, kLimits, name, otp, command, (uint64_t)time(NULL),
                        bridgeUptimeSeconds());
}
