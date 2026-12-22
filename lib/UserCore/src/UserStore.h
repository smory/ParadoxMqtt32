// The bridge's users. A user stands for a user code of the panel: the bridge keeps that code, and a command on
// the in topic names the user and proves who sends it with the one-time code of an authenticator app, so the
// panel code itself never travels over MQTT:
//   {"user":"anna","otp":"123456","Command":"arm","Subcommand":"0"}
//
// A user has
// - a name (lower case letters, digits, "-", "_" and "."), which the command gives;
// - what the user may do: disarm, arm, stay, sleep, bypass, status, outputs, set the clock;
// - the panel code and the key of the authenticator app. Both are kept sealed with the board's key (see
//   portal::Crypto) and are opened only for the moment a command of this user is checked. Nothing gives them
//   back: not the portal, not MQTT.
//
// A one-time code is accepted when it is the code of the current 30 seconds or of a step next to it (the
// limits say how many), and only once: a code that was accepted, and every older one of that user, is refused
// from then on. So that this also holds after a restart, the newest accepted step is saved (UsedSteps) before
// the command runs. A clock that is set back makes no old code new either: a code from clearly before the
// newest step accepted for anybody is refused for everybody. Wrong codes are counted per user, and too many of
// them in a short time lock the user for a while.
//
// The bridge keeps the users in /users.json (src/Users).
#ifndef USER_STORE_H
#define USER_STORE_H

#include <stddef.h>
#include <stdint.h>

#include <ArduinoJson.h>
#include <ParadoxCommand.h>  // the commands, and the longest user name a command can carry
#include <PortalPassword.h>  // portal::Crypto

namespace usercore {

const size_t kMaxUsers = 8;
const size_t kNameMaxLength = paradox::kCommandUserMaxLength;
const size_t kCodeMaxDigits = 6;  // a panel code has 4 digits, or 6

// A key of the authenticator app, in bytes. Shortest: 80 bits, 16 characters of Base32, the shortest the apps
// are given anywhere. A key the bridge makes has 160 bits (32 characters), as RFC 4226 recommends.
const size_t kKeyMinBytes = 10;
const size_t kKeyMaxBytes = 40;
const size_t kNewKeyBytes = 20;
// A key of kNewKeyBytes as formatKey() writes it: 32 characters in groups of four
const size_t kNewKeyTextLength = 39;

// ---- What a user may do

// The numbers are saved in /users.json and sealed with every user: never change one.
const uint8_t kMayDisarm = 0x01;
const uint8_t kMayArm = 0x02;       // arm away
const uint8_t kMayStay = 0x04;
const uint8_t kMaySleep = 0x08;
const uint8_t kMayBypass = 0x10;
const uint8_t kMayStatus = 0x20;    // panelstatus, armstate, readzones
const uint8_t kMayOutputs = 0x40;   // PGM_ON, PGM_OFF
const uint8_t kMaySetClock = 0x80;  // setdate
const size_t kPermissionCount = 8;

// For the portal: what bit `index` (0 to 7) allows, as a few words. NULL beyond.
const char* permissionLabel(size_t index);

// What a user needs for a command (paradox::kCmd...). 0 for a command nobody may run in a user's name.
uint8_t permissionForCommand(uint8_t command);

// ---- Names and keys as the portal's form gives them

enum class NameProblem { None, Empty, TooLong, BadCharacter };
// A name is 1 to kNameMaxLength characters: a-z, 0-9, "-", "_" and ".". Upper case isn't accepted here: turn
// what was typed into lower case first (lowerCase()).
NameProblem checkName(const char* name);
const char* nameProblemText(NameProblem problem);  // a sentence for the user, NULL for None
void lowerCase(char* text);

enum class KeyProblem { None, NotBase32, TooShort, TooLong };
// The key as it was typed (Base32, see base32Decode) to its bytes. key needs kKeyMaxBytes.
KeyProblem parseKey(const char* text, uint8_t* key, size_t* keySize);
const char* keyProblemText(KeyProblem problem);  // a sentence for the user, NULL for None
// The key as text for the authenticator app, in groups of four: "ABCD EFGH ...". out needs room for all of it
// (kNewKeyTextLength + 1 bytes for a key of kNewKeyBytes); false when it doesn't fit.
bool formatKey(const uint8_t* key, size_t keySize, char* out, size_t outSize);

// ---- A user

// What is kept sealed. Clear it after use (portal::wipe).
struct Secret {
  char code[kCodeMaxDigits + 1];  // the panel code's digits
  uint8_t key[kKeyMaxBytes];
  uint8_t keySize;
};

// The sealed record holds the secret together with the user's name and what the user may do, so it opens only
// for that user with those rights: a record moved to another user in the file, or rights changed there, make
// the user unreadable instead of working. It is filled up to one length, so it doesn't show how long the key
// is.
const size_t kSecretRecordSize = 1 + 1 + (kNameMaxLength + 1) + (kCodeMaxDigits + 1) + 1 + kKeyMaxBytes;
const size_t kSealedSecretSize = kSecretRecordSize + portal::kSealOverhead;
// The key's name for the board's crypto. Never rename: the records on the boards are sealed for it.
extern const char kSealPurpose[];

struct User {
  char name[kNameMaxLength + 1];
  uint8_t permissions;
  uint8_t sealed[kSealedSecretSize];
  bool readable;  // the sealed record opens on this board

  // Not saved: what the checks of this user's one-time codes have seen since the bridge started
  uint32_t lastStep;        // the newest time step a code was accepted for; older codes and this one are used up
  uint8_t failures;         // wrong codes in the current run of them
  uint32_t firstFailureAt;  // when that run began (seconds since the bridge started)
  bool locked;
  uint32_t lockedUntil;     // seconds since the bridge started
};

// ---- Checking a command's one-time code

struct OtpLimits {
  uint8_t stepsBack;              // how many older codes are still accepted (the code of each 30 s before now)
  uint8_t stepsAhead;             // ...and how many newer ones, for an app whose clock is ahead
  uint8_t attempts;               // this many wrong codes...
  uint32_t attemptWindowSeconds;  // ...within this time lock the user...
  uint32_t lockSeconds;           // ...for this long
};

// Where the newest accepted time step is kept, so that a used code stays used after a restart (and whatever
// the clock says then). The board keeps it in its flash.
class UsedSteps {
 public:
  virtual ~UsedSteps() {}
  // Keep `step`, which is newer than every step kept before. False when it couldn't be kept: the code is then
  // not accepted.
  virtual bool keep(uint32_t step) = 0;
};

enum class OtpResult {
  Accepted,     // the code is right and new, and the user may run the command: `code` is the panel code
  Refused,      // no such user, or a wrong code: one answer for both, so it doesn't tell which names exist
  Used,         // the code is right but was accepted before, or is older than one that was
  Locked,       // the user is locked: nothing was checked or counted
  LockedNow,    // a wrong code, and with it the user is locked
  NotAllowed,   // the code is right and new, but the user may not run this command. The code is used up.
  Unreadable,   // the user's sealed record doesn't open on this board
  NotKept,      // the code is right and new, but couldn't be kept as used (UsedSteps): not accepted
};

struct OtpAnswer {
  OtpResult result;
  int user;                       // the user's index; -1 when there is no such user
  uint32_t lockSeconds;           // Locked, LockedNow: how long the lock still lasts
  char code[kCodeMaxDigits + 1];  // Accepted: the user's panel code. Clear it after use.
};

class Users {
 public:
  Users();

  size_t count() const { return count_; }
  const User& at(size_t index) const { return users_[index]; }
  // The index of the user with this name (lower case), -1 when there is none.
  int find(const char* name) const;

  // False: the bridge runs no command that carries a panel code ("password"), only commands of its users.
  bool panelCodes() const { return panelCodes_; }
  void setPanelCodes(bool on) { panelCodes_ = on; }

  // The changes the portal makes. A false result leaves everything as it was.
  // name: checked with checkName(), and not in use. secret: a code of digits and a key of kKeyMinBytes to
  // kKeyMaxBytes.
  bool add(portal::Crypto& crypto, const char* name, uint8_t permissions, const Secret& secret);
  // New rights and secret for a user (seals them again).
  bool change(portal::Crypto& crypto, size_t index, uint8_t permissions, const Secret& secret);
  void remove(size_t index);
  // End the user's lock and forget the wrong codes counted.
  void unlock(size_t index);

  // The user's secret. False (and secret cleared) when the record doesn't open on this board.
  bool open(portal::Crypto& crypto, size_t index, Secret* secret) const;

  // How long the user's lock still lasts; 0 when the user isn't locked. now: seconds since the bridge started.
  uint32_t lockSecondsLeft(size_t index, uint32_t now) const;

  // The file: {"codes":1,"users":[{"name":"anna","may":35,"secret":"<the sealed record as hex>"}]}
  void toJson(JsonDocument& json) const;
  // Replaces the users with the file's (what the checks have seen is forgotten: call it at start). An entry
  // without a usable name is left out; one whose record is damaged, or doesn't open with `crypto`, is kept as
  // unreadable, so the portal can show and replace it.
  void fromJson(JsonVariantConst json, portal::Crypto& crypto);

  // At start: the newest time step kept by UsedSteps. Codes up to it are used up for every user.
  void setUsedStep(uint32_t step);

  // Check the one-time code of a command and say what to do with it. name: as the command gave it, in lower
  // case. otp: the code's text; anything but six digits is a wrong code. command: paradox::kCmd...
  // unixSeconds: the time now (the caller makes sure the clock is set). uptimeSeconds: since the bridge
  // started, which the lock is counted in: the clock can be set, this can't.
  OtpAnswer checkOtp(portal::Crypto& crypto, UsedSteps& used, const OtpLimits& limits, const char* name,
                     const char* otp, uint8_t command, uint64_t unixSeconds, uint32_t uptimeSeconds);

 private:
  bool seal(portal::Crypto& crypto, const char* name, uint8_t permissions, const Secret& secret,
            uint8_t* sealed) const;
  void countFailure(User& user, const OtpLimits& limits, uint32_t now, OtpAnswer& answer);

  User users_[kMaxUsers];
  size_t count_;
  bool panelCodes_;
  uint32_t usedStep_;  // the newest step kept by UsedSteps
};

}  // namespace usercore

#endif
