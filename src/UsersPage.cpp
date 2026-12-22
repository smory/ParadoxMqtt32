#include "UsersPage.h"

#include <memory>
#include <new>

#include <PortalText.h>
#include <UserStore.h>

#include "BridgeUsers.h"
#include "DeviceCrypto.h"
#include "WifiLink.h"
#include "main.h"

namespace {

const char kPath[] = "/users";

// Which of the page's forms was posted
const char kFieldForm[] = "form";
const char kFormOptions[] = "options";
const char kFormAdd[] = "add";
const char kFormChange[] = "change";

const char kFieldUser[] = "user";  // the user's name: typed in the form that adds one, hidden in a user's form
const char kFieldCode[] = "user_code";
const char kFieldKey[] = "user_key";
const char kFieldNewKey[] = "user_newkey";
const char kFieldUnlock[] = "user_unlock";
const char kFieldRemove[] = "user_remove";
const char kFieldMayPrefix[] = "may";  // "may0" to "may7": what the user may do, by the right's bit
const char kFieldPanelCodes[] = "panel_codes";

const char kLocksHint[] = "Saving locks the portal again.";

// A key as it is typed: its 64 characters at most, and what separates its groups
const uint16_t kKeyFieldLength = 96;

const portal::Field kPanelCodesField = {
  kFieldPanelCodes,
  "Run commands with a panel code too",
  "The commands as they were before there were users: {\"password\":\"1234\",\"Command\":\"arm\"}. Home "
  "Assistant's alarm panel sends such commands. Untick it once nothing needs them: the bridge then runs only "
  "the commands of the users below, and a panel code sent over MQTT is good for nothing.",
  portal::FieldType::Checkbox, false, 1, 0, 0,
};

const portal::Field kNameField = {
  kFieldUser, "Name",
  "What a command gives as \"user\": letters a-z, digits, \"-\", \"_\" and \".\", at most 16.",
  portal::FieldType::Text, true, usercore::kNameMaxLength, 0, 0,
};

const portal::Field kCodeField = {
  kFieldCode, "Panel code",
  USE6DigitCode ? "The user code on the panel that this user's commands run with: 6 digits."
                : "The user code on the panel that this user's commands run with: 4 digits.",
  portal::FieldType::Password, true, USE6DigitCode ? 6 : 4, 0, 0,
};

// In a user's form the code isn't marked as required: the browser has to let the form through without it, to
// remove the user. changeUser() asks for it.
const portal::Field kCodeAgainField = {
  kFieldCode, "Panel code",
  USE6DigitCode ? "Needed for every change, to show that you know it: the user's code on the panel, 6 digits. "
                  "It takes the place of the saved one. Not needed to remove the user."
                : "Needed for every change, to show that you know it: the user's code on the panel, 4 digits. "
                  "It takes the place of the saved one. Not needed to remove the user.",
  portal::FieldType::Password, false, USE6DigitCode ? 6 : 4, 0, 0,
};

const portal::Field kFirstKeyField = {
  kFieldKey, "Authenticator key",
  "Leave it empty: the bridge then makes a key and shows it once, after saving. Or enter a key of your own, in "
  "Base32, 16 to 64 characters.",
  portal::FieldType::Password, false, kKeyFieldLength, 0, 0,
};

const portal::Field kOtherKeyField = {
  kFieldKey, "Authenticator key", "Only to replace it with a key of your own: Base32, 16 to 64 characters.",
  portal::FieldType::Password, true, kKeyFieldLength, 0, 0,
};

const portal::Field kNewKeyField = {
  kFieldNewKey, "Make a new key",
  "The bridge makes a key and shows it once, after saving. The key in the authenticator app stops working.",
  portal::FieldType::Checkbox, false, 1, 0, 0,
};

const portal::Field kUnlockField = {
  kFieldUnlock, "Unlock", "End the lock now.", portal::FieldType::Checkbox, false, 1, 0, 0,
};

const portal::Field kRemoveField = {
  kFieldRemove, "Remove this user", NULL, portal::FieldType::Checkbox, false, 1, 0, 0,
};

const char* onOff(bool on){
  return on ? portal::kCheckboxOn : portal::kCheckboxOff;
}

void mayFieldName(char* out, size_t outSize, size_t bit){
  snprintf(out, outSize, "%s%u", kFieldMayPrefix, (unsigned)bit);
}

// What the posted form ticked of the things a user may do.
uint8_t postedPermissions(const PortalRequest& request){
  uint8_t may = 0;
  for (size_t bit = 0; bit < usercore::kPermissionCount; bit++)
  {
    char name[12];
    mayFieldName(name, sizeof(name), bit);
    if (request.has(name))
    {
      may |= (uint8_t)(1u << bit);
    }
  }
  return may;
}

void writePermissions(portal::HtmlWriter& page, uint8_t may){
  portal::writeChecksBegin(page, "May");
  for (size_t bit = 0; bit < usercore::kPermissionCount; bit++)
  {
    char name[12];
    mayFieldName(name, sizeof(name), bit);
    portal::writeCheck(page, name, usercore::permissionLabel(bit), (may & (1u << bit)) != 0);
  }
  portal::writeChecksEnd(page);
}

enum class Posted {
  Empty,  // the field was left empty
  Good,   // taken over into the secret
  Bad,    // not usable: message says why
};

// The panel code the form posted, into secret.
Posted postedCode(const PortalRequest& request, usercore::Secret& secret, char* message, size_t messageSize){
  String code = request.secret(kFieldCode);
  code.trim();
  Posted result = Posted::Empty;
  if (code.length() > 0 && paradox::isValidUserCode(code.c_str(), USE6DigitCode))
  {
    memset(secret.code, 0, sizeof(secret.code));
    memcpy(secret.code, code.c_str(), code.length());
    result = Posted::Good;
  }
  else if (code.length() > 0)
  {
    strlcpy(message, USE6DigitCode ? "The panel code has 6 digits." : "The panel code has 4 digits.", messageSize);
    result = Posted::Bad;
  }
  wipeSecret(code);
  return result;
}

// The key the form posted, into secret; or, when the field is empty and makeNew says so, a key the bridge
// makes. made: true for such a key.
Posted postedKey(const PortalRequest& request, bool makeNew, usercore::Secret& secret, bool* made, char* message,
                 size_t messageSize){
  *made = false;
  String typed = request.secret(kFieldKey);
  typed.trim();
  Posted result = Posted::Empty;
  if (typed.length() > 0 && request.has(kFieldNewKey))
  {
    strlcpy(message, "Enter a key of your own or have a new one made, not both.", messageSize);
    result = Posted::Bad;
  }
  else if (typed.length() > 0)
  {
    uint8_t key[usercore::kKeyMaxBytes];
    size_t keySize = 0;
    usercore::KeyProblem problem = usercore::parseKey(typed.c_str(), key, &keySize);
    if (problem == usercore::KeyProblem::None)
    {
      memset(secret.key, 0, sizeof(secret.key));
      memcpy(secret.key, key, keySize);
      secret.keySize = (uint8_t)keySize;
      result = Posted::Good;
    }
    else
    {
      strlcpy(message, usercore::keyProblemText(problem), messageSize);
      result = Posted::Bad;
    }
    portal::wipe(key, sizeof(key));
  }
  else if (makeNew)
  {
    memset(secret.key, 0, sizeof(secret.key));
    if (deviceCrypto().random(secret.key, usercore::kNewKeyBytes))
    {
      secret.keySize = usercore::kNewKeyBytes;
      *made = true;
      result = Posted::Good;
    }
    else
    {
      strlcpy(message, "The board couldn't make a key.", messageSize);
      result = Posted::Bad;
    }
  }
  wipeSecret(typed);
  return result;
}

// What the page says after a save. A key the bridge made is in it: the only time it is shown.
void describeSaved(const char* name, const char* what, const usercore::Secret& secret, bool madeKey, char* message,
                   size_t messageSize){
  char key[usercore::kNewKeyTextLength + 1] = "";
  if (madeKey && usercore::formatKey(secret.key, secret.keySize, key, sizeof(key)))
  {
    snprintf(message, messageSize, "User %s is %s. Its new key for the authenticator app, shown only this once: %s",
             name, what, key);
  }
  else
  {
    snprintf(message, messageSize, "User %s is %s.", name, what);
  }
  portal::wipe(key, sizeof(key));
}

class UsersPage : public PortalPage {
 public:
  const char* path() const override { return kPath; }
  const char* title() const override { return "Users"; }
  // Not on the setup access point: panel codes have no business on a network with a password from the source
  bool visible() const override { return !inSetupMode(); }

  void write(portal::HtmlWriter& page, const PortalRequest& request, bool showPosted) override {
    const usercore::Users& users = bridgeUsers();
    // Of a form that was just rejected: what was ticked and the name that was typed, never a code or a key
    String postedForm = showPosted ? request.value(kFieldForm) : String();
    String postedUser = showPosted ? request.value(kFieldUser) : String();
    postedUser.toLowerCase();

    writeProblems(page, users);

    char text[512];
    snprintf(text, sizeof(text),
             "A user stands for a user code of the panel, which the bridge keeps. A command on the in topic names "
             "the user and carries the current code of the user's authenticator app instead of the panel code: "
             "{\"user\":\"anna\",\"otp\":\"123456\",\"Command\":\"arm\",\"Subcommand\":\"0\"}. A code works once. "
             "%d wrong codes within %d minutes lock the user for %d minutes.",
             UserOtpAttempts, UserOtpAttemptWindowSeconds / 60, UserLockSeconds / 60);
    portal::writeCardBegin(page, "Commands with a one-time code", text);
    portal::writeFormBegin(page, kPath, request.formToken());
    portal::writeHidden(page, kFieldForm, kFormOptions);
    bool panelCodes = postedForm == kFormOptions ? request.has(kFieldPanelCodes) : users.panelCodes();
    portal::writeField(page, kPanelCodesField, onOff(panelCodes), false);
    portal::writeFormEnd(page, "Save", kLocksHint);
    portal::writeCardEnd(page);

    uint32_t now = bridgeUptimeSeconds();
    for (size_t i = 0; i < users.count(); i++)
    {
      const usercore::User& user = users.at(i);
      bool posted = postedForm == kFormChange && postedUser == user.name;
      writeUserForm(page, request, user, users.lockSecondsLeft(i, now), posted);
    }

    if (users.count() == usercore::kMaxUsers)
    {
      snprintf(text, sizeof(text), "The bridge keeps at most %u users. Remove one to add another.",
               (unsigned)usercore::kMaxUsers);
      portal::writeNote(page, portal::NoteKind::Info, text);
      return;
    }
    bool posted = postedForm == kFormAdd;
    portal::writeCardBegin(page, "Add a user",
                           "In the authenticator app, add an account by typing its key (\"Enter a setup key\"), as "
                           "a time-based one. The app's own choices fit: 6 digits, a new code every 30 seconds.");
    portal::writeFormBegin(page, kPath, request.formToken());
    portal::writeHidden(page, kFieldForm, kFormAdd);
    portal::writeField(page, kNameField, posted ? postedUser.c_str() : "", false);
    writePermissions(page, posted ? postedPermissions(request) : 0);
    portal::writeField(page, kCodeField, "", false);
    portal::writeField(page, kFirstKeyField, "", false);
    portal::writeFormEnd(page, "Add user", kLocksHint);
    portal::writeCardEnd(page);
  }

  SaveResult save(const PortalRequest& request, char* message, size_t messageSize) override {
    if (!deviceCryptoWorks())
    {
      // Nothing may be sealed with a key that isn't the board's
      strlcpy(message, "The board's crypto isn't available at this start, so nothing can be saved here. Restart "
                       "the bridge.",
              messageSize);
      return SaveResult::Rejected;
    }
    // The users as they will be. They replace the ones in use only when they are written (saveUsers()).
    std::unique_ptr<usercore::Users> next(new (std::nothrow) usercore::Users(bridgeUsers()));
    if (!next)
    {
      strlcpy(message, "The bridge is out of memory. Try again.", messageSize);
      return SaveResult::Rejected;
    }
    String form = request.value(kFieldForm);
    if (form == kFormOptions)
    {
      return saveOptions(request, *next, message, messageSize);
    }
    if (form == kFormAdd)
    {
      return addUser(request, *next, message, messageSize);
    }
    if (form == kFormChange)
    {
      return changeUser(request, *next, message, messageSize);
    }
    strlcpy(message, "That wasn't one of this page's forms.", messageSize);
    return SaveResult::Rejected;
  }

 private:
  static void writeProblems(portal::HtmlWriter& page, const usercore::Users& users){
    if (!deviceCryptoWorks())
    {
      portal::writeNote(page, portal::NoteKind::Error,
                        "The board's crypto isn't available at this start, so the users can't be read or saved, "
                        "and none of their commands run. Restart the bridge.");
      return;
    }
    if (usersFileUnreadable())
    {
      portal::writeNote(page, portal::NoteKind::Error,
                        "The saved users can't be read. The bridge doesn't know whether commands with a panel "
                        "code were switched off, so it runs no command at all until this page is saved: save "
                        "the first box the way you want it, then add the users again.");
    }
    const char* problem = userCommandsProblem();
    if (problem != NULL && users.count() > 0)
    {
      char text[160];
      snprintf(text, sizeof(text), "Commands of users don't run right now: %s.", problem);
      portal::writeNote(page, portal::NoteKind::Warning, text);
    }
  }

  // The form of one user. lockSeconds: how long the user's lock still lasts. posted: this form was just
  // rejected, so its boxes show what was ticked.
  static void writeUserForm(portal::HtmlWriter& page, const PortalRequest& request, const usercore::User& user,
                            uint32_t lockSeconds, bool posted){
    portal::writeCardBegin(page, user.name, NULL);
    if (!user.readable)
    {
      portal::writeNote(page, portal::NoteKind::Warning,
                        "The panel code and the key of this user can't be read on this board (the users come "
                        "from another board, or the board's key was erased), so its commands don't run. Enter "
                        "the panel code, and a key or \"Make a new key\". Or remove the user.");
    }
    if (lockSeconds > 0)
    {
      char text[96];
      snprintf(text, sizeof(text), "Locked for another %lu min after wrong one-time codes.",
               (unsigned long)((lockSeconds + 59) / 60));
      portal::writeNote(page, portal::NoteKind::Warning, text);
    }
    portal::writeFormBegin(page, kPath, request.formToken());
    portal::writeHidden(page, kFieldForm, kFormChange);
    portal::writeHidden(page, kFieldUser, user.name);
    writePermissions(page, posted ? postedPermissions(request) : user.permissions);
    // The saved key stays when its field is left empty (a field marked as required says so instead of asking
    // for a value), and the page never carries it. Of a user that can't be read there is no key to keep: its
    // field is a plain one, which the browser lets through empty (to remove the user), and changeUser() asks
    // for a key.
    portal::Field key = kOtherKeyField;
    key.required = user.readable;
    portal::writeField(page, kCodeAgainField, "", false);
    portal::writeField(page, key, "", user.readable);
    portal::writeField(page, kNewKeyField, onOff(posted && request.has(kFieldNewKey)), false);
    if (lockSeconds > 0)
    {
      portal::writeField(page, kUnlockField, onOff(posted && request.has(kFieldUnlock)), false);
    }
    portal::writeField(page, kRemoveField, onOff(posted && request.has(kFieldRemove)), false);
    portal::writeFormEnd(page, "Save user", kLocksHint);
    portal::writeCardEnd(page);
  }

  static SaveResult store(const usercore::Users& next, char* message, size_t messageSize){
    if (saveUsers(next))
    {
      return SaveResult::Saved;
    }
    strlcpy(message, "The users couldn't be saved.", messageSize);
    return SaveResult::Rejected;
  }

  static SaveResult saveOptions(const PortalRequest& request, usercore::Users& next, char* message,
                                size_t messageSize){
    bool panelCodes = request.has(kFieldPanelCodes);
    next.setPanelCodes(panelCodes);
    SaveResult result = store(next, message, messageSize);
    if (result == SaveResult::Saved)
    {
      strlcpy(message,
              panelCodes          ? "Commands with a panel code run."
              : next.count() == 0 ? "Commands with a panel code are switched off. There are no users, so the "
                                    "bridge runs no command at all now."
                                  : "Commands with a panel code are switched off: only the users' commands run.",
              messageSize);
    }
    return result;
  }

  static SaveResult addUser(const PortalRequest& request, usercore::Users& next, char* message, size_t messageSize){
    String name = request.value(kFieldUser);
    name.toLowerCase();
    usercore::NameProblem nameProblem = usercore::checkName(name.c_str());
    if (nameProblem != usercore::NameProblem::None)
    {
      strlcpy(message, usercore::nameProblemText(nameProblem), messageSize);
      return SaveResult::Rejected;
    }
    if (next.find(name.c_str()) >= 0)
    {
      strlcpy(message, "There is a user with this name already.", messageSize);
      return SaveResult::Rejected;
    }
    if (next.count() == usercore::kMaxUsers)
    {
      strlcpy(message, "There is no room for another user.", messageSize);
      return SaveResult::Rejected;
    }
    uint8_t may = postedPermissions(request);
    if (may == 0)
    {
      strlcpy(message, "Tick what the user may do.", messageSize);
      return SaveResult::Rejected;
    }

    usercore::Secret secret;
    memset(&secret, 0, sizeof(secret));
    bool madeKey = false;
    SaveResult result = SaveResult::Rejected;
    Posted code = postedCode(request, secret, message, messageSize);
    if (code == Posted::Empty)
    {
      strlcpy(message, "Enter the user's panel code.", messageSize);
    }
    else if (code == Posted::Good && postedKey(request, true, secret, &madeKey, message, messageSize) == Posted::Good)
    {
      if (!next.add(deviceCrypto(), name.c_str(), may, secret))
      {
        strlcpy(message, "The user couldn't be sealed for saving.", messageSize);
      }
      else
      {
        result = store(next, message, messageSize);
      }
    }
    if (result == SaveResult::Saved)
    {
      describeSaved(name.c_str(), "added", secret, madeKey, message, messageSize);
    }
    portal::wipe(&secret, sizeof(secret));
    return result;
  }

  static SaveResult changeUser(const PortalRequest& request, usercore::Users& next, char* message,
                               size_t messageSize){
    // By its name, not by its place in the list
    String name = request.value(kFieldUser);
    int index = next.find(name.c_str());
    if (index < 0)
    {
      strlcpy(message, "There is no such user any more. Open the page again.", messageSize);
      return SaveResult::Rejected;
    }
    if (request.has(kFieldRemove))
    {
      next.remove((size_t)index);
      SaveResult result = store(next, message, messageSize);
      if (result == SaveResult::Saved)
      {
        snprintf(message, messageSize, "User %s is removed.", name.c_str());
      }
      return result;
    }
    uint8_t may = postedPermissions(request);
    if (may == 0)
    {
      strlcpy(message, "Tick what the user may do, or remove the user.", messageSize);
      return SaveResult::Rejected;
    }

    // Every change takes the panel code again, and that code is the one saved from then on. The saved code is
    // never carried over into a changed user: otherwise whoever got into the portal could give a user a key
    // of their own, or more rights, and send commands with a panel code they never knew. (The typed code isn't
    // compared with the saved one either: an answer to that would let the saved code be guessed here.)
    // Only the saved key is kept, unless the form brings another one. Of a user that can't be read there is
    // none to keep.
    usercore::Secret secret;
    bool readable = next.open(deviceCrypto(), (size_t)index, &secret);
    memset(secret.code, 0, sizeof(secret.code));
    bool madeKey = false;
    SaveResult result = SaveResult::Rejected;
    Posted code = postedCode(request, secret, message, messageSize);
    Posted key = Posted::Bad;
    if (code == Posted::Empty)
    {
      strlcpy(message, "Enter the user's panel code: every change needs it.", messageSize);
    }
    else if (code == Posted::Good)
    {
      key = postedKey(request, request.has(kFieldNewKey), secret, &madeKey, message, messageSize);
      if (key == Posted::Empty && !readable)
      {
        strlcpy(message, "This user can't be read on this board: enter a key, or tick \"Make a new key\".",
                messageSize);
        key = Posted::Bad;
      }
    }
    if (key != Posted::Bad)
    {
      if (!next.change(deviceCrypto(), (size_t)index, may, secret))
      {
        strlcpy(message, "The user couldn't be sealed for saving.", messageSize);
      }
      else
      {
        if (request.has(kFieldUnlock))
        {
          next.unlock((size_t)index);
        }
        result = store(next, message, messageSize);
      }
    }
    if (result == SaveResult::Saved)
    {
      describeSaved(name.c_str(), "saved", secret, madeKey, message, messageSize);
    }
    portal::wipe(&secret, sizeof(secret));
    return result;
  }
};

UsersPage thePage;

}  // namespace

PortalPage* usersPage(){
  return &thePage;
}
