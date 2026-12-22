#include "BridgeSettings.h"

#include <FS.h>
#include <SPIFFS.h>

#include <MqttLogin.h>
#include <PortalAccess.h>
#include <SealedText.h>

#include "DeviceCrypto.h"
#include "Log.h"
#include "Mqtt.h"
#include "PortalServers.h"

static const char* const kConfigFile = "/config.json";
// A save writes this file first and renames it, so a power cut during a save leaves the old settings or the new
// ones, never half a file (which would take the bridge off MQTT).
static const char* const kTempFile = "/config.tmp";

// For deviceCrypto(): the key the logins are sealed with. Never rename: the files on the boards depend on it.
static const char kSealPurpose[] = "mqtt-login";
// A sealed setting's key in /config.json is its name with this added
static const char kSealedSuffix[] = "_sealed";

// The settings' names: the keys in /config.json. Never rename one.
static const char kPlainOn[] = "mqtt_plain";
static const char kPlainServer[] = "mqtt_server";
static const char kPlainPort[] = "mqtt_port";
static const char kPlainUser[] = "mqtt_user";
static const char kPlainPassword[] = "mqtt_password";
static const char kTlsOn[] = "mqtt_tls";
static const char kTlsServer[] = "mqtt_tls_server";
static const char kTlsPort[] = "mqtt_tls_port";
static const char kTlsSameLogin[] = "mqtt_tls_same_login";
static const char kTlsUser[] = "mqtt_tls_user";
static const char kTlsPassword[] = "mqtt_tls_password";
static const char kTlsCertificates[] = "mqtt_tls_cert";
static const char kTlsName[] = "mqtt_tls_name";
// (The portal's script knows "portal_https" too: see kScript in lib/PortalCore/PortalHtml.cpp)
const char kSettingPortalHttp[] = "portal_http";
const char kSettingPortalHttps[] = "portal_https";

// Where the logins would go, with the settings as they are now.
static mqttcore::LoginRoutes savedRoutes(){
  mqttcore::LoginRoutes routes = {
    portal::checkboxOn(mqttPlainSettings.enabled),
    mqttPlainSettings.server,
    mqttPlainSettings.port,
    mqttTlsSettings.server,
    mqttTlsSettings.port,
    mqttTlsName,
    mqttTlsCertificates,
    portal::checkboxOn(mqttTlsSameLogin),
  };
  return routes;
}

static bool checkMqttPage(const NewSettings& next, char* message, size_t messageSize){
  if (!portal::checkboxOn(next.value(kPlainOn)) && !portal::checkboxOn(next.value(kTlsOn)))
  {
    strlcpy(message, "Switch on at least one of the two MQTT connections.", messageSize);
    return false;
  }

  // A saved password that the form keeps stays with its broker (see lib/MqttCore/MqttLogin.h)
  mqttcore::LoginRoutes saved = savedRoutes();
  mqttcore::LoginRoutes after = {
    portal::checkboxOn(next.value(kPlainOn)),
    next.value(kPlainServer),
    next.value(kPlainPort),
    next.value(kTlsServer),
    next.value(kTlsPort),
    next.value(kTlsName),
    next.value(kTlsCertificates),
    portal::checkboxOn(next.value(kTlsSameLogin)),
  };
  if (next.kept(kPlainPassword) && !mqttcore::plainLoginStaysWithItsBrokers(saved, after))
  {
    strlcpy(message, "Type the MQTT password again (or remove it): the settings that decide where it is sent, "
                     "or whether it is sent unencrypted, have changed.", messageSize);
    return false;
  }
  if (next.kept(kTlsPassword) && !mqttcore::tlsLoginStaysWithItsBroker(saved, after))
  {
    strlcpy(message, "Type the TLS password again (or remove it): the settings that decide where it is sent "
                     "have changed.", messageSize);
    return false;
  }
  return true;
}

static const SettingPage kMqttPage = {"/mqtt", "MQTT", checkMqttPage, true};

// Never both off: the portal is the only way to switch one on again. (Whether HTTPS has a certificate to run
// with, whether the form came over HTTPS and whether it changes the certificate is checked where that is known:
// see PortalPages.cpp.)
static bool checkAccessPage(const NewSettings& next, char* message, size_t messageSize){
  portal::AccessForm form = {
    portal::checkboxOn(next.value(kSettingPortalHttp)), portal::checkboxOn(next.value(kSettingPortalHttps)), true, true,
    false,
  };
  portal::AccessProblem problem = portal::checkAccess(form);
  if (problem != portal::AccessProblem::None)
  {
    strlcpy(message, portal::accessProblemText(problem), messageSize);
    return false;
  }
  return true;
}

// Not on the first-time setup form: a new board has no certificate yet, and is set up over HTTP
static const SettingPage kAccessPage = {"/settings", "Settings", checkAccessPage, false};

static const SettingGroup kPlain = {
  &kMqttPage, "Unencrypted connection",
  "MQTT without encryption, usually on port 1883. What is sent this way can be read on the network: the alarm's "
  "messages, the alarm codes in commands, and this user name and password.",
};
static const SettingGroup kTls = {
  &kMqttPage, "Encrypted connection (TLS)",
  "MQTT over TLS, usually on port 8883. Before the bridge sends anything, it checks that the broker's "
  "certificate is genuine and made for this server.",
};

static const SettingGroup kAccess = {
  &kAccessPage, "Portal access",
  "How a browser reaches this portal. One of the two always stays on.",
};

static const SettingPage* const kPages[] = {&kMqttPage, &kAccessPage};
static const SettingGroup* const kGroups[] = {&kPlain, &kTls, &kAccess};

// Longest value a buffer holds
#define MAX_LENGTH(buffer) (sizeof(buffer) - 1)

using portal::FieldType;

static const bool kSealed = true;
static const bool kNotSealed = false;

// The settings, in the order the portal shows them. The defaults are in main.h.
// Each entry: group, {name, label, help, type, required, longest value, smallest and largest number}, default,
// buffer, sealed, used with
static const BridgeSetting kSettings[] = {
  {&kPlain,
   {kPlainOn, "Use the unencrypted connection", NULL, FieldType::Checkbox, false,
    MAX_LENGTH(mqttPlainSettings.enabled), 0, 0},
   portal::kCheckboxOn, mqttPlainSettings.enabled, kNotSealed, NULL},
  {&kPlain,
   {kPlainServer, "MQTT server", "Host name or IP address of the broker.", FieldType::Text, true,
    MAX_LENGTH(mqttPlainSettings.server), 0, 0},
   mqtt_server, mqttPlainSettings.server, kNotSealed, kPlainOn},
  {&kPlain,
   {kPlainPort, "MQTT port", NULL, FieldType::Number, true, MAX_LENGTH(mqttPlainSettings.port), 1, 65535},
   mqtt_port, mqttPlainSettings.port, kNotSealed, kPlainOn},
  {&kPlain,
   {kPlainUser, "MQTT user name", "Leave empty if the broker asks for no login.", FieldType::Text, false,
    MAX_LENGTH(mqttPlainSettings.user), 0, 0},
   mqtt_user, mqttPlainSettings.user, kSealed, NULL},
  {&kPlain,
   {kPlainPassword, "MQTT password", NULL, FieldType::Password, false, MAX_LENGTH(mqttPlainSettings.password), 0, 0},
   mqtt_password, mqttPlainSettings.password, kSealed, NULL},

  {&kTls,
   {kTlsOn, "Use the encrypted connection", NULL, FieldType::Checkbox, false, MAX_LENGTH(mqttTlsSettings.enabled),
    0, 0},
   portal::kCheckboxOff, mqttTlsSettings.enabled, kNotSealed, NULL},
  {&kTls,
   {kTlsServer, "TLS server",
    "Host name or IP address of the broker: one that its certificate is made for (see \"Name in the "
    "certificate\" below).",
    FieldType::Text, true, MAX_LENGTH(mqttTlsSettings.server), 0, 0},
   "", mqttTlsSettings.server, kNotSealed, kTlsOn},
  {&kTls,
   {kTlsPort, "TLS port", NULL, FieldType::Number, true, MAX_LENGTH(mqttTlsSettings.port), 1, 65535},
   mqtt_tls_port, mqttTlsSettings.port, kNotSealed, kTlsOn},
  {&kTls,
   {kTlsSameLogin, "Same user name and password as the unencrypted connection",
    "Otherwise the two below. A login that also goes over the unencrypted connection can be read on the network.",
    FieldType::Checkbox, false, MAX_LENGTH(mqttTlsSameLogin), 0, 0},
   portal::kCheckboxOff, mqttTlsSameLogin, kNotSealed, NULL},
  {&kTls,
   {kTlsUser, "TLS user name", "Leave empty if the broker asks for no login.", FieldType::Text, false,
    MAX_LENGTH(mqttTlsSettings.user), 0, 0},
   "", mqttTlsSettings.user, kSealed, NULL},
  {&kTls,
   {kTlsPassword, "TLS password", NULL, FieldType::Password, false, MAX_LENGTH(mqttTlsSettings.password), 0, 0},
   "", mqttTlsSettings.password, kSealed, NULL},
  {&kTls,
   {kTlsCertificates, "Broker's certificate",
    "Only for a broker whose certificate isn't signed by a public certificate authority: paste the broker's "
    "certificate (a self-signed one), or the certificate of your own authority that signed it, as PEM text. "
    "Never a private key. Leave empty otherwise.",
    FieldType::Certificates, false, MAX_LENGTH(mqttTlsCertificates), 0, 0},
   "", mqttTlsCertificates, kNotSealed, kTlsOn},
  {&kTls,
   {kTlsName, "Name in the certificate",
    "Only when the certificate is made for another name than the server above: for a host name, for example, "
    "while the server above is an IP address.",
    FieldType::Text, false, MAX_LENGTH(mqttTlsName), 0, 0},
   "", mqttTlsName, kNotSealed, NULL},

  {&kAccess,
   {kSettingPortalHttp, "HTTP (unencrypted)",
    "The portal at http://" Hostname ".local. What is typed and shown here can be read on the network, the "
    "portal password included. It can be switched off from the portal opened over HTTPS.",
    FieldType::Checkbox, false, MAX_LENGTH(portalHttpOn), 0, 0},
   portal::kCheckboxOn, portalHttpOn, kNotSealed, NULL},
  {&kAccess,
   {kSettingPortalHttps, "HTTPS (encrypted)",
    "The portal at https://" Hostname ".local. Needs a certificate: see below. With HTTP switched off, an "
    "http:// address still leads on to the https:// one.",
    FieldType::Checkbox, false, MAX_LENGTH(portalHttpsOn), 0, 0},
   portal::kCheckboxOff, portalHttpsOn, kNotSealed, NULL},
};

// The stored form of the longest sealed setting, with its terminating zero
static const size_t kStoredSize =
    2 * (portal::kSealedLabelMaxLength + 1 + portal::kSealedTextMaxLength + 1 + portal::kSealOverhead) + 1;

static bool plainSecretsInFile = false;
static bool unreadableSecrets = false;

size_t settingCount(){
  return sizeof(kSettings) / sizeof(kSettings[0]);
}

const BridgeSetting& settingAt(size_t index){
  return kSettings[index];
}

size_t settingGroupCount(){
  return sizeof(kGroups) / sizeof(kGroups[0]);
}

const SettingGroup& settingGroupAt(size_t index){
  return *kGroups[index];
}

size_t settingPageCount(){
  return sizeof(kPages) / sizeof(kPages[0]);
}

const SettingPage& settingPageAt(size_t index){
  return *kPages[index];
}

const SettingPage& accessSettingPage(){
  return kAccessPage;
}

const BridgeSetting* findSetting(const char* name){
  for (const BridgeSetting& setting : kSettings)
  {
    if (strcmp(setting.field.name, name) == 0)
    {
      return &setting;
    }
  }
  return NULL;
}

static void setValue(const BridgeSetting& setting, const char* value){
  strlcpy(setting.value, value, setting.field.maxLength + 1);
}

static void sealedKey(const BridgeSetting& setting, char* out, size_t outSize){
  snprintf(out, outSize, "%s%s", setting.field.name, kSealedSuffix);
}

// A sealed setting's value from the file.
static void loadSealed(const BridgeSetting& setting, JsonDocument& json){
  char key[48];
  sealedKey(setting, key, sizeof(key));
  const char* stored = json[key];
  if (stored != NULL)
  {
    bool opened = deviceCryptoWorks() &&
                  portal::unsealText(deviceCrypto(), kSealPurpose, setting.field.name, stored,
                                     setting.field.maxLength, setting.value, setting.field.maxLength + 1);
    if (!opened)
    {
      trc(F("A sealed setting can't be read on this board"));
      setting.value[0] = 0;
      unreadableSecrets = true;
    }
    return;
  }
  // As plain text: written by a firmware that didn't seal yet
  const char* plain = json[setting.field.name];
  if (plain != NULL)
  {
    setValue(setting, plain);
    plainSecretsInFile = plainSecretsInFile || plain[0] != 0;
  }
}

void loadSettings(){
  for (const BridgeSetting& setting : kSettings)
  {
    setValue(setting, setting.defaultValue);
  }
  plainSecretsInFile = false;
  unreadableSecrets = false;

  if (!SPIFFS.begin(true))
  {
    trc(F("failed to mount FS"));
    return;
  }
  trc(F("mounted file system"));
  if (!SPIFFS.exists(kConfigFile) && SPIFFS.exists(kTempFile))
  {
    SPIFFS.rename(kTempFile, kConfigFile);  // a save was interrupted after the old file was removed
  }
  if (!SPIFFS.exists(kConfigFile))
  {
    trc(F("File /config.json doesnt exist"));
    return;
  }
  File file = SPIFFS.open(kConfigFile, "r");
  if (!file)
  {
    return;
  }
  JsonDocument json;
  DeserializationError error = deserializeJson(json, file);
  file.close();
  if (error)
  {
    trc(F("failed to load json config"));
    return;
  }
  for (const BridgeSetting& setting : kSettings)
  {
    if (setting.sealed)
    {
      loadSealed(setting, json);
      continue;
    }
    // A setting the file doesn't have (or not as text) keeps its default
    const char* value = json[setting.field.name];
    if (value != NULL)
    {
      setValue(setting, value);
    }
  }
  trc(F("parsed json"));
}

bool saveSettings(const NewSettings& next){
  JsonDocument json;
  for (const BridgeSetting& setting : kSettings)
  {
    const char* value = next.value(setting.field.name);
    if (!setting.sealed)
    {
      json[setting.field.name] = value;
      continue;
    }
    char key[48];
    char stored[kStoredSize];
    sealedKey(setting, key, sizeof(key));
    if (!deviceCryptoWorks() || !portal::sealText(deviceCrypto(), kSealPurpose, setting.field.name, value,
                                                  setting.field.maxLength, stored, sizeof(stored)))
    {
      // Never as plain text instead
      trc(F("A setting couldn't be sealed: settings not saved"));
      return false;
    }
    // As String: the document copies both, the buffers here are gone before it is written
    json[String(key)] = String(stored);
  }

  File file = SPIFFS.open(kTempFile, "w");
  if (!file)
  {
    trc(F("failed to open config file for writing"));
    return false;
  }
  size_t written = serializeJson(json, file);
  file.close();
  if (written == 0 || written != measureJson(json))
  {
    trc(F("failed to write the config file"));
    SPIFFS.remove(kTempFile);
    return false;
  }
  // From here on the new settings are the saved ones: should the rename fail, the next start picks up the
  // temporary file.
  SPIFFS.remove(kConfigFile);
  if (!SPIFFS.rename(kTempFile, kConfigFile))
  {
    trc(F("Can't rename the config file"));
  }
  plainSecretsInFile = false;
  unreadableSecrets = false;
  return true;
}

// The settings as they are in use.
namespace {
class SettingsInUse : public NewSettings {
 public:
  const char* value(const char* name) const override {
    const BridgeSetting* setting = findSetting(name);
    return setting != NULL ? setting->value : "";
  }
  bool kept(const char* name) const override { return true; }
};
}  // namespace

bool settingsHavePlainSecrets(){
  return plainSecretsInFile;
}

bool sealStoredSecrets(){
  return saveSettings(SettingsInUse());
}

bool settingsHaveUnreadableSecrets(){
  return unreadableSecrets;
}
