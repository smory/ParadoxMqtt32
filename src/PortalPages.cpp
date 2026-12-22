#include "PortalPages.h"

#include <WiFi.h>

#include <PortalPassword.h>
#include <PortalText.h>

#include "BridgeSettings.h"
#include "BrokerCertificate.h"
#include "Discovery.h"
#include "Mqtt.h"
#include "NetworkSetup.h"
#include "PanelInfo.h"
#include "Portal.h"
#include "PortalAuth.h"
#include "UsersPage.h"
#include "WifiLink.h"
#include "ZoneConfig.h"
#include "ZoneState.h"
#include "Zones.h"
#include "main.h"

static bool onSetupAccessPoint(){
  return inSetupMode();
}

static bool onNetwork(){
  return !inSetupMode();
}

// ---- Status

namespace {

class StatusPage : public PortalPage {
 public:
  const char* path() const override { return "/"; }
  const char* title() const override { return "Status"; }

  void write(portal::HtmlWriter& page, const PortalRequest& request, bool showPosted) override {
    char network[33];
    savedWifiNetwork(network, sizeof(network));
    String address = (inSetupMode() ? WiFi.softAPIP() : WiFi.localIP()).toString();

    char panelModel[40] = "";
    char panelFirmware[32] = "";
    if (panelInfoKnown())
    {
      const char* name = paradox::panelModelName(panelInfo().productId);
      if (name != NULL)
      {
        strlcpy(panelModel, name, sizeof(panelModel));
      }
      else
      {
        snprintf(panelModel, sizeof(panelModel), "Unknown (product %u)", panelInfo().productId);
      }
      paradox::formatPanelFirmware(panelInfo(), panelFirmware, sizeof(panelFirmware));
    }

    static const size_t kMaxBrokers = 2;
    portal::BrokerView brokers[kMaxBrokers];
    size_t brokerCount = mqttBrokerCount() < kMaxBrokers ? mqttBrokerCount() : kMaxBrokers;
    for (size_t i = 0; i < brokerCount; i++)
    {
      MqttBrokerStatus status = mqttBrokerStatus(i);
      brokers[i] = {status.title,   status.on,          status.server, status.port, status.connected,
                    status.problem, status.certificate, status.certificateWarning};
    }

    if (settingsHaveUnreadableSecrets())
    {
      portal::writeNote(page, portal::NoteKind::Warning,
                        "A saved MQTT user name or password can't be read on this board (the settings come from "
                        "another board, or the board's key was erased). Enter the login again on the MQTT page.");
    }
    if (updatePasswordUnreadable())
    {
      portal::writeNote(page, portal::NoteKind::Warning,
                        "An update password is saved, but this board can't read it (the settings come from "
                        "another board, or the board's key was erased). Updates over Wi-Fi are off, and settings "
                        "can't be saved, until a new one is entered on the Updates page.");
    }
    else if (otaPassword[0] == 0)
    {
      portal::writeNote(page, portal::NoteKind::Warning,
                        "Firmware updates over Wi-Fi have no password: anyone on your network can flash the "
                        "bridge, and a firmware of their own can read what the bridge keeps. Set one on the "
                        "Updates page.");
    }
    portal::StatusView view = {
      (uint32_t)(millis() / 1000),
      ESP.getFreeHeap(),
      inSetupMode(),
      network,
      (int)WiFi.RSSI(),
      address.c_str(),
      Hostname,
      brokers,
      brokerCount,
      panelInfoKnown() ? panelModel : NULL,
      panelFirmware,
    };
    portal::writeStatus(page, view);
  }
};

// ---- Portal password

class NewPasswordPart : public FormPart {
 public:
  // firstOnly: only shown while no password is set (on the Setup page; later the Password page changes it).
  explicit NewPasswordPart(bool firstOnly) : firstOnly_(firstOnly) {}

  bool shown() const override {
    return !firstOnly_ || portalPasswordState() == portal::PasswordState::NotSet;
  }

  void write(portal::HtmlWriter& page, const PortalRequest& request, bool showPosted) override {
    bool change = portalPasswordState() == portal::PasswordState::Set;
    portal::writeCardBegin(page, "Portal password",
                           change ? "The password that unlocks this portal."
                                  : "Protects this portal: from now on it is needed to open it.");
    portal::writeNewPasswordFields(page, change);
    portal::writeCardEnd(page);
  }

  bool check(const PortalRequest& request, char* message, size_t messageSize) override {
    String password = request.secret(portal::kFieldPassword);
    String repeat = request.secret(portal::kFieldPasswordRepeat);
    portal::PasswordProblem problem = portal::checkNewPassword(password.c_str(), repeat.c_str());
    wipeSecret(password);
    wipeSecret(repeat);
    if (problem != portal::PasswordProblem::None)
    {
      strlcpy(message, portal::passwordProblemText(problem), messageSize);
      return false;
    }
    if (portalPasswordState() != portal::PasswordState::Set)
    {
      return true;
    }

    // Changing the password takes the current one again, even though the portal is unlocked
    String current = request.secret(portal::kFieldPasswordCurrent);
    PasswordResult result = checkPortalPassword(current.c_str());
    wipeSecret(current);
    switch (result)
    {
      case PasswordResult::Right:
        return true;
      case PasswordResult::Wrong:
        strlcpy(message, "The current password isn't right.", messageSize);
        break;
      case PasswordResult::Wait:
        snprintf(message, messageSize, "Too many wrong passwords. Try again in %lu s.",
                 (unsigned long)((portalSession().loginWaitMs(millis()) + 999) / 1000));
        break;
      case PasswordResult::Unavailable:
        strlcpy(message, "This board can't check passwords.", messageSize);
        break;
    }
    return false;
  }

  SaveResult apply(const PortalRequest& request, char* message, size_t messageSize) override {
    String password = request.secret(portal::kFieldPassword);
    bool saved = setPortalPassword(password.c_str());
    wipeSecret(password);
    if (!saved)
    {
      strlcpy(message, "The portal password couldn't be saved.", messageSize);
      return SaveResult::Rejected;
    }
    return SaveResult::Saved;
  }

 private:
  bool firstOnly_;
};

// ---- Wi-Fi

class WifiPart : public FormPart {
 public:
  // scanLink: the address of the part's page with "?scan=1", which searches for networks first.
  explicit WifiPart(const char* scanLink) : scanLink_(scanLink) {}

  void write(portal::HtmlWriter& page, const PortalRequest& request, bool showPosted) override {
    if (!showPosted && request.has("scan"))
    {
      searchWifiNetworks();
    }
    char saved[33];
    savedWifiNetwork(saved, sizeof(saved));
    size_t count = 0;
    const portal::WifiNetwork* networks = wifiNetworksFound(&count);
    // As they were sent: spaces at the ends belong to a network's name
    String chosen = request.secret(portal::kFieldWifiChoice);
    String typed = request.secret(portal::kFieldWifiSsid);
    portal::WifiView view = {
      saved, networks, count, networks != NULL, showPosted ? chosen.c_str() : NULL, showPosted ? typed.c_str() : NULL,
      scanLink_,
    };
    portal::writeCardBegin(page, "Wi-Fi", "The network the bridge joins. It restarts to join another one.");
    portal::writeWifiFields(page, view);
    portal::writeCardEnd(page);
  }

  bool check(const PortalRequest& request, char* message, size_t messageSize) override {
    char ssid[33];
    switch (chosenNetwork(request, ssid))
    {
      case Choice::Keep:
        if (wifiNetworkSaved())
        {
          return true;
        }
        strlcpy(message, "Choose a Wi-Fi network.", messageSize);
        return false;
      case Choice::None:
        strlcpy(message, "Choose a Wi-Fi network, or enter the name of one (at most 32 characters).", messageSize);
        return false;
      case Choice::Join:
        break;
    }
    // WPA: 8 to 63 characters, or the 64 hex digits of the key itself
    size_t passwordLength = request.secret(portal::kFieldWifiPassword).length();
    if (passwordLength != 0 && (passwordLength < 8 || passwordLength > 64))
    {
      strlcpy(message, "A Wi-Fi password has 8 to 63 characters. Leave it empty for a network without one.",
              messageSize);
      return false;
    }
    return true;
  }

  SaveResult apply(const PortalRequest& request, char* message, size_t messageSize) override {
    char ssid[33];
    if (chosenNetwork(request, ssid) != Choice::Join)
    {
      // Keep: also not a network that an earlier form chose and that was then rejected for another reason
      forgetWifiNetworkForNextStart();
      return SaveResult::Saved;
    }
    String password = request.secret(portal::kFieldWifiPassword);
    setWifiNetworkForNextStart(ssid, password.c_str());
    wipeSecret(password);
    return SaveResult::SavedRestart;
  }

 private:
  enum class Choice { Keep, Join, None };

  // What the form chose. For Join, ssid (33 bytes) gets the network's name.
  static Choice chosenNetwork(const PortalRequest& request, char* ssid){
    String choice = request.secret(portal::kFieldWifiChoice);
    if (choice == portal::kWifiKeep)
    {
      return Choice::Keep;
    }
    String name;
    if (choice == portal::kWifiOther)
    {
      name = request.secret(portal::kFieldWifiSsid);
    }
    else if (choice.startsWith(portal::kWifiSsidPrefix))
    {
      name = choice.substring(strlen(portal::kWifiSsidPrefix));
    }
    if (name.length() == 0 || name.length() > 32)
    {
      return Choice::None;
    }
    strlcpy(ssid, name.c_str(), 33);
    return Choice::Join;
  }

  const char* scanLink_;
};

// ---- Settings (BridgeSettings)

// "Remove the saved one": the checkbox of a password field (see portal::writeField).
static bool removeRequested(const PortalRequest& request, const BridgeSetting& setting){
  char name[48];
  snprintf(name, sizeof(name), "%s_clear", setting.field.name);
  return request.has(name);
}

// The values a posted form gives the settings: what every setting will be when the form is saved.
class PostedSettings : public NewSettings {
 public:
  // page: the page whose settings the form has, NULL for a form with all of them. The others stay as they are.
  PostedSettings(const PortalRequest& request, const SettingPage* page)
      : values_(new String[settingCount()]), kept_(new bool[settingCount()]) {
    for (size_t i = 0; i < settingCount(); i++)
    {
      const BridgeSetting& setting = settingAt(i);
      kept_[i] = false;
      if (page != NULL && setting.group->page != page)
      {
        values_[i] = (const char*)setting.value;
        kept_[i] = setting.field.type == portal::FieldType::Password && setting.value[0] != 0;
        continue;
      }
      switch (setting.field.type)
      {
        case portal::FieldType::Checkbox:
          // A box that isn't ticked posts nothing
          values_[i] = request.has(setting.field.name) ? portal::kCheckboxOn : portal::kCheckboxOff;
          break;
        case portal::FieldType::Password:
          values_[i] = request.secret(setting.field.name);
          // Left empty: the saved one stays, unless it is to be removed
          if (values_[i].length() == 0 && !removeRequested(request, setting))
          {
            values_[i] = (const char*)setting.value;
            kept_[i] = setting.value[0] != 0;
          }
          break;
        case portal::FieldType::Certificates:
          values_[i] = request.value(setting.field.name);
          if (values_[i].length() > 0)
          {
            portal::tidyPem(values_[i].begin());
            values_[i] = String(values_[i].c_str());  // tidying made it shorter: set the length right
          }
          break;
        default:
          values_[i] = request.value(setting.field.name);
          break;
      }
    }
  }

  ~PostedSettings() override {
    for (size_t i = 0; i < settingCount(); i++)
    {
      if (settingAt(i).sealed || settingAt(i).field.type == portal::FieldType::Password)
      {
        wipeSecret(values_[i]);
      }
    }
    delete[] values_;
    delete[] kept_;
  }

  PostedSettings(const PostedSettings&) = delete;
  PostedSettings& operator=(const PostedSettings&) = delete;

  const char* value(const char* name) const override {
    for (size_t i = 0; i < settingCount(); i++)
    {
      if (strcmp(settingAt(i).field.name, name) == 0)
      {
        return values_[i].c_str();
      }
    }
    return "";
  }

  bool kept(const char* name) const override {
    for (size_t i = 0; i < settingCount(); i++)
    {
      if (strcmp(settingAt(i).field.name, name) == 0)
      {
        return kept_[i];
      }
    }
    return false;
  }

  const char* valueAt(size_t index) const { return values_[index].c_str(); }
  bool keptAt(size_t index) const { return kept_[index]; }

 private:
  String* values_;
  bool* kept_;
};

// What the crypto library says about certificates that passed the form's own check, and with checkDates also
// what the clock says.
static bool checkCertificates(const BridgeSetting& setting, const char* pem, bool checkDates, char* message,
                              size_t messageSize){
  mqttcore::ValidityPeriod periods[kMaxBrokerCertificates];
  size_t count = 0;
  if (!readCertificates(pem, periods, kMaxBrokerCertificates, &count))
  {
    snprintf(message, messageSize, "%s can't be read as certificates. Copy the whole PEM text again.",
             setting.field.label);
    return false;
  }
  if (count > kMaxBrokerCertificates)
  {
    snprintf(message, messageSize, "%s can hold at most %u certificates.", setting.field.label,
             (unsigned)kMaxBrokerCertificates);
    return false;
  }
  mqttcore::Moment now;
  if (!checkDates || !clockNow(&now))
  {
    return true;  // without a clock: the bridge checks the dates once it has one (see Mqtt.cpp)
  }
  mqttcore::Moment when;
  char date[11];
  mqttcore::Validity validity = mqttcore::validityAt(periods, count, now, &when);
  mqttcore::formatDate(when, date, sizeof(date));
  switch (validity)
  {
    case mqttcore::Validity::Expired:
      snprintf(message, messageSize, "%s expired on %s.", setting.field.label, date);
      return false;
    case mqttcore::Validity::NotYetValid:
      snprintf(message, messageSize, "%s is valid only from %s.", setting.field.label, date);
      return false;
    case mqttcore::Validity::Valid:
      break;
  }
  return true;
}

class SettingsPart : public FormPart {
 public:
  // page: the settings of this page, NULL for all pages.
  explicit SettingsPart(const SettingPage* page) : page_(page) {}

  void write(portal::HtmlWriter& page, const PortalRequest& request, bool showPosted) override {
    for (size_t g = 0; g < settingGroupCount(); g++)
    {
      const SettingGroup& group = settingGroupAt(g);
      if (page_ != NULL && group.page != page_)
      {
        continue;
      }
      portal::writeCardBegin(page, group.title, group.intro);
      for (size_t i = 0; i < settingCount(); i++)
      {
        const BridgeSetting& setting = settingAt(i);
        if (setting.group == &group)
        {
          writeSetting(page, setting, request, showPosted);
        }
      }
      portal::writeCardEnd(page);
    }
  }

  bool check(const PortalRequest& request, char* message, size_t messageSize) override {
    PostedSettings posted(request, page_);
    for (size_t i = 0; i < settingCount(); i++)
    {
      const BridgeSetting& setting = settingAt(i);
      if (!mine(setting) || posted.keptAt(i))
      {
        continue;  // a kept password was checked when it was saved
      }
      // What the setting is for is switched on (its connection, for example): only then it is needed
      bool used = setting.usedWith == NULL || portal::checkboxOn(posted.value(setting.usedWith));
      portal::Field field = setting.field;
      field.required = field.required && used;
      portal::FieldProblem problem = portal::checkField(field, posted.valueAt(i));
      if (problem != portal::FieldProblem::None)
      {
        portal::describeProblem(field, problem, message, messageSize);
        return false;
      }
      if (field.type == portal::FieldType::Certificates &&
          !checkPostedCertificates(setting, posted.valueAt(i), used, message, messageSize))
      {
        return false;
      }
    }
    for (size_t p = 0; p < settingPageCount(); p++)
    {
      const SettingPage& page = settingPageAt(p);
      if ((page_ == NULL || page_ == &page) && page.check != NULL && !page.check(posted, message, messageSize))
      {
        return false;
      }
    }
    return true;
  }

  SaveResult apply(const PortalRequest& request, char* message, size_t messageSize) override {
    // Only the file changes: the bridge goes on with the settings it started with until it restarts, which it
    // does right after this (see saveSettings())
    PostedSettings posted(request, page_);
    if (!saveSettings(posted))
    {
      strlcpy(message, "The settings couldn't be saved.", messageSize);
      return SaveResult::Rejected;
    }
    return SaveResult::SavedRestart;
  }

 private:
  bool mine(const BridgeSetting& setting) const {
    return page_ == NULL || setting.group->page == page_;
  }

  // Certificates are looked at when the form changes them, and when it switches on what they are for (used:
  // that is switched on in the form). Not with every save: the page sends the saved certificates back unchanged,
  // and when those have expired, the page must still save, to switch their connection off, for example. The
  // connection itself refuses expired ones (see Mqtt.cpp). Their dates count only when they are used.
  static bool checkPostedCertificates(const BridgeSetting& setting, const char* posted, bool used, char* message,
                                      size_t messageSize){
    if (posted[0] == 0)
    {
      return true;
    }
    bool changed = strcmp(posted, setting.value) != 0;
    const BridgeSetting* usedWith = setting.usedWith != NULL ? findSetting(setting.usedWith) : NULL;
    bool switchedOn = used && usedWith != NULL && !portal::checkboxOn(usedWith->value);
    if (!changed && !switchedOn)
    {
      return true;
    }
    return checkCertificates(setting, posted, used, message, messageSize);
  }

  static void writeSetting(portal::HtmlWriter& page, const BridgeSetting& setting, const PortalRequest& request,
                           bool showPosted){
    // A field that is needed only with its box ticked isn't marked as required: the browser would refuse the
    // form with the box unticked. The bridge checks it (see check()).
    portal::Field field = setting.field;
    field.required = field.required && setting.usedWith == NULL;
    switch (field.type)
    {
      case portal::FieldType::Password:
        // Never with a value: neither the saved one nor the one just typed
        portal::writeField(page, field, "", setting.value[0] != 0);
        break;
      case portal::FieldType::Checkbox:
        portal::writeField(page, field,
                           !showPosted ? setting.value : request.has(field.name) ? portal::kCheckboxOn
                                                                                  : portal::kCheckboxOff,
                           false);
        break;
      case portal::FieldType::Certificates:
      {
        // What was typed only when it is certificates: a private key pasted by mistake isn't sent back
        String typed = showPosted ? request.value(field.name) : String();
        bool showTyped = showPosted && (typed.length() == 0 || portal::looksLikeCertificates(typed.c_str()));
        portal::writeField(page, field, showTyped ? typed.c_str() : setting.value, false);
        break;
      }
      default:
        portal::writeField(page, field, showPosted ? request.value(field.name).c_str() : setting.value, false);
        break;
    }
  }

  const SettingPage* page_;
};

// A page of settings. Made at start, one per SettingPage, and kept for good.
struct SettingsPage {
  explicit SettingsPage(const SettingPage& settings)
      : part(&settings),
        parts{&part},
        page(settings.path, settings.title, "The settings are saved.", parts, 1, onNetwork) {}

  SettingsPart part;
  FormPart* parts[1];
  FormPage page;
};

StatusPage statusPage;

NewPasswordPart firstPasswordPart(true);
WifiPart setupWifiPart("/setup?scan=1");
SettingsPart allSettingsPart(NULL);
FormPart* const setupParts[] = {&firstPasswordPart, &setupWifiPart, &allSettingsPart};
FormPage setupPage("/setup", "Setup", "The settings are saved.", setupParts, 3, onSetupAccessPoint);

WifiPart wifiPart("/wifi?scan=1");
FormPart* const wifiParts[] = {&wifiPart};
FormPage wifiPage("/wifi", "Wi-Fi", "The Wi-Fi network is saved.", wifiParts, 1, onNetwork);

NewPasswordPart passwordPart(false);
FormPart* const passwordParts[] = {&passwordPart};
FormPage passwordPage("/password", "Password", "The portal password is set.", passwordParts, 1);

// ---- Zones (ZoneConfig)

const char kFieldAttributeLabel[] = "attr_label";
const char kFieldAttributeType[] = "attr_type";
const char kFieldAttributeTypeName[] = "attr_typename";

// The zones the panel uses, each with a box to broadcast it and its sensor kind, and which attributes go out
// with every zone. Saved to /zoneconfig.json and used at once, without a restart.
class ZonesPart : public FormPart {
 public:
  void write(portal::HtmlWriter& page, const PortalRequest& request, bool showPosted) override {
    const zonecore::Settings& saved = zoneConfig();

    portal::writeCardBegin(page, "Zones",
                           "A ticked zone is broadcast over MQTT and shown in Home Assistant. Untick it to stop "
                           "both. The list next to it says what kind of sensor the zone is, which sets its icon "
                           "in Home Assistant. The panel doesn't know that, so it is not specified until you "
                           "choose it.");
    if (!zoneDefinitionsKnown())
    {
      portal::writeNote(page, portal::NoteKind::Info,
                        "The zones are listed here once the bridge has read them from the panel: after the first "
                        "command with a valid code, panelstatus for example.");
    }
    const char* kinds[kKindCount];
    for (size_t i = 0; i < kKindCount; i++)
    {
      kinds[i] = zonecore::sensorKindName((zonecore::SensorKind)i);
    }
    int listed = 0;
    for (int zone = 1; zone <= paradox::kZoneCount; zone++)
    {
      if (!zoneInUse(zone))
      {
        continue;
      }
      char name[16];
      portal::zoneFieldName(name, sizeof(name), portal::kFieldZonePrefix, zone);
      bool broadcast = showPosted ? request.has(name) : saved.broadcast[zone - 1];
      zonecore::SensorKind kind = saved.kind[zone - 1];
      if (showPosted)
      {
        portal::zoneFieldName(name, sizeof(name), portal::kFieldZoneKindPrefix, zone);
        zonecore::parseSensorKind(request.value(name).c_str(), &kind);  // not a kind: the saved one stays
      }
      portal::ZoneRow row = {zone, zoneLabel(zone), broadcast, kinds, kKindCount, (size_t)kind};
      portal::writeZoneRow(page, row);
      listed++;
    }
    if (zoneDefinitionsKnown() && listed == 0)
    {
      portal::writeNote(page, portal::NoteKind::Info, "The panel uses no zones.");
    }
    portal::writeCardEnd(page);

    portal::writeCardBegin(page, "Zone attributes",
                           "What Home Assistant gets of every zone as its attributes, besides open and closed. "
                           "What is ticked is kept on the MQTT broker and in Home Assistant's history.");
    writeAttribute(page, kFieldAttributeLabel, "Label",
                   "The zone's name on the panel, usually a room. Unticked, the label is published nowhere: the "
                   "panel's events on the out topic and the HomeKit zone topic leave it out too.",
                   showPosted ? request.has(kFieldAttributeLabel) : saved.attributes.label);
    writeAttribute(page, kFieldAttributeType, "Zone type", "The panel's number for how the zone arms.",
                   showPosted ? request.has(kFieldAttributeType) : saved.attributes.zoneType);
    writeAttribute(page, kFieldAttributeTypeName, "Zone type name",
                   "The same in words, such as \"Instant (Sleep/Full Arm)\": in which arm modes the zone is armed.",
                   showPosted ? request.has(kFieldAttributeTypeName) : saved.attributes.zoneTypeFriendly);
    portal::writeCardEnd(page);
  }

  bool check(const PortalRequest& request, char* message, size_t messageSize) override {
    for (int zone = 1; zone <= paradox::kZoneCount; zone++)
    {
      zonecore::SensorKind kind;
      if (posted(request, zone) && !postedKind(request, zone, &kind))
      {
        snprintf(message, messageSize, "Zone %d: choose its sensor kind from the list.", zone);
        return false;
      }
    }
    return true;
  }

  SaveResult apply(const PortalRequest& request, char* message, size_t messageSize) override {
    zonecore::Settings next = zoneConfig();
    next.attributes = {request.has(kFieldAttributeLabel), request.has(kFieldAttributeType),
                       request.has(kFieldAttributeTypeName)};
    for (int zone = 1; zone <= paradox::kZoneCount; zone++)
    {
      // Only the zones the form listed. The others stay as they are: a zone the panel got since the page was
      // shown isn't switched off because its box is missing.
      if (!posted(request, zone))
      {
        continue;
      }
      char name[16];
      portal::zoneFieldName(name, sizeof(name), portal::kFieldZonePrefix, zone);
      next.broadcast[zone - 1] = request.has(name);  // a box that isn't ticked posts nothing
      postedKind(request, zone, &next.kind[zone - 1]);
    }
    if (!saveZoneConfig(next))
    {
      strlcpy(message, "The zone settings couldn't be saved.", messageSize);
      return SaveResult::Rejected;
    }
    // Used from now on, without a restart: announce the zones as they are now (which of them, and their device
    // classes) and bring what the brokers retain of them in line. Without a broker right now, both happen when
    // one connects.
    publishDiscovery();
    publishZoneTopics();
    return SaveResult::Saved;
  }

 private:
  static const size_t kKindCount = (size_t)zonecore::SensorKind::Count;

  // True when the form listed the zone: its list of kinds is always posted then.
  static bool posted(const PortalRequest& request, int zone){
    char name[16];
    portal::zoneFieldName(name, sizeof(name), portal::kFieldZoneKindPrefix, zone);
    return request.has(name);
  }

  static bool postedKind(const PortalRequest& request, int zone, zonecore::SensorKind* kind){
    char name[16];
    portal::zoneFieldName(name, sizeof(name), portal::kFieldZoneKindPrefix, zone);
    return zonecore::parseSensorKind(request.value(name).c_str(), kind);
  }

  static void writeAttribute(portal::HtmlWriter& page, const char* name, const char* label, const char* help,
                             bool on){
    portal::Field field = {name, label, help, portal::FieldType::Checkbox, false, 1, 0, 0};
    portal::writeField(page, field, on ? portal::kCheckboxOn : portal::kCheckboxOff, false);
  }
};

ZonesPart zonesPart;
FormPart* const zonesParts[] = {&zonesPart};
FormPage zonesPage("/zones", "Zones", "The zone settings are saved and in use.", zonesParts, 1, onNetwork);

}  // namespace

void startPortal(WebServer& server){
  portalAuthBegin();
  portalBegin(server);

  addPortalPage(&statusPage);
  addPortalPage(&setupPage);
  addPortalPage(&wifiPage);
  for (size_t i = 0; i < settingPageCount(); i++)
  {
    addPortalPage(&(new SettingsPage(settingPageAt(i)))->page);
  }
  addPortalPage(&zonesPage);
  addPortalPage(usersPage());
  addPortalPage(&passwordPage);
}
