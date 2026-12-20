#include "PortalPages.h"

#include <WiFi.h>

#include <PortalPassword.h>
#include <PortalText.h>

#include "BridgeSettings.h"
#include "DeviceCrypto.h"
#include "Mqtt.h"
#include "PanelInfo.h"
#include "Portal.h"
#include "PortalAuth.h"
#include "WifiLink.h"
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

    portal::StatusView view = {
      (uint32_t)(millis() / 1000),
      ESP.getFreeHeap(),
      inSetupMode(),
      network,
      (int)WiFi.RSSI(),
      address.c_str(),
      Hostname,
      Mqtt_ServerAddress,
      Mqtt_ServerPort,
      client.connected(),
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

class SettingsPart : public FormPart {
 public:
  // group: the settings of this group, NULL for all groups.
  explicit SettingsPart(const SettingGroup* group) : group_(group) {}

  void write(portal::HtmlWriter& page, const PortalRequest& request, bool showPosted) override {
    for (size_t g = 0; g < settingGroupCount(); g++)
    {
      const SettingGroup& group = settingGroupAt(g);
      if (group_ != NULL && group_ != &group)
      {
        continue;
      }
      portal::writeCardBegin(page, group.title, group.intro);
      for (size_t i = 0; i < settingCount(); i++)
      {
        const BridgeSetting& setting = settingAt(i);
        if (setting.group != &group)
        {
          continue;
        }
        if (setting.field.type == portal::FieldType::Password)
        {
          portal::writeField(page, setting.field, "", setting.value[0] != 0);
        }
        else if (showPosted)
        {
          portal::writeField(page, setting.field, request.value(setting.field.name).c_str(), false);
        }
        else
        {
          portal::writeField(page, setting.field, setting.value, false);
        }
      }
      portal::writeCardEnd(page);
    }
  }

  bool check(const PortalRequest& request, char* message, size_t messageSize) override {
    for (size_t i = 0; i < settingCount(); i++)
    {
      const BridgeSetting& setting = settingAt(i);
      if (!mine(setting))
      {
        continue;
      }
      portal::FieldProblem problem;
      if (setting.field.type == portal::FieldType::Password)
      {
        String posted = request.secret(setting.field.name);
        if (posted.length() > 0)
        {
          problem = portal::checkField(setting.field, posted.c_str());
        }
        else
        {
          // Left empty: the saved value stays, unless there is none or it is to be removed
          bool empty = setting.value[0] == 0 || removeRequested(request, setting);
          problem = setting.field.required && empty ? portal::FieldProblem::Missing : portal::FieldProblem::None;
        }
        wipeSecret(posted);
      }
      else
      {
        problem = portal::checkField(setting.field, request.value(setting.field.name).c_str());
      }
      if (problem != portal::FieldProblem::None)
      {
        portal::describeProblem(setting.field, problem, message, messageSize);
        return false;
      }
    }
    return true;
  }

  SaveResult apply(const PortalRequest& request, char* message, size_t messageSize) override {
    for (size_t i = 0; i < settingCount(); i++)
    {
      const BridgeSetting& setting = settingAt(i);
      if (!mine(setting))
      {
        continue;
      }
      size_t size = setting.field.maxLength + 1;
      if (setting.field.type == portal::FieldType::Password)
      {
        String posted = request.secret(setting.field.name);
        if (posted.length() > 0)
        {
          strlcpy(setting.value, posted.c_str(), size);
        }
        else if (removeRequested(request, setting))
        {
          portal::wipe(setting.value, size);
        }
        wipeSecret(posted);
      }
      else
      {
        strlcpy(setting.value, request.value(setting.field.name).c_str(), size);
      }
    }
    if (!saveSettings())
    {
      strlcpy(message, "The settings couldn't be saved.", messageSize);
      return SaveResult::Rejected;
    }
    return SaveResult::SavedRestart;
  }

 private:
  bool mine(const BridgeSetting& setting) const {
    return group_ == NULL || setting.group == group_;
  }

  // The "Remove the saved one" checkbox of a password field (see portal::writeField).
  static bool removeRequested(const PortalRequest& request, const BridgeSetting& setting){
    char name[48];
    snprintf(name, sizeof(name), "%s_clear", setting.field.name);
    return request.has(name);
  }

  const SettingGroup* group_;
};

// The page of one group of settings. Made at start, one per group, and kept for good.
struct SettingsPage {
  explicit SettingsPage(const SettingGroup& group)
      : part(&group), parts{&part}, page(group.path, group.title, "The settings are saved.", parts, 1, onNetwork) {}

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

}  // namespace

void startPortal(WebServer& server){
  deviceCryptoBegin();
  portalAuthBegin();
  portalBegin(server);

  addPortalPage(&statusPage);
  addPortalPage(&setupPage);
  addPortalPage(&wifiPage);
  for (size_t i = 0; i < settingGroupCount(); i++)
  {
    addPortalPage(&(new SettingsPage(settingGroupAt(i)))->page);
  }
  addPortalPage(&passwordPage);
}
