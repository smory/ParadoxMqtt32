#include "SetupPortal.h"

#include <WiFi.h>
#include <WiFiManager.h>

#include <memory>
#include <vector>

#include "BridgeSettings.h"
#include "Log.h"
#include "main.h"

// WiFiManager with its page head made public, so added pages look like the portal's own.
class BridgePortal : public WiFiManager {
 public:
  using WiFiManager::getHTTPHead;

  // During a save: no Wi-Fi network was entered (to keep the saved one), so WiFiManager won't connect.
  bool savingWithoutNetwork() const { return _ssid.length() == 0; }
};

// What a password field shows when a password is saved. The page never carries the saved password itself: anyone
// who joins the portal's access point could read it in the page source (type='password' only hides it on screen).
// Left as it is, the saved password is kept; cleared, the password is removed.
static const char kSavedPasswordMask[] = "********";

struct PortalPage {
  const char* path;
  const char* title;
  PortalPageHandler handler;
};

static const int kMaxPortalPages = 8;
static PortalPage pages[kMaxPortalPages];
static int pageCount = 0;

// The portal while joinWifi() runs, NULL otherwise
static BridgePortal* activePortal = NULL;
static bool shouldSaveSettings = false;

// WiFiManager's own pages
static const char* const kReservedPaths[] = {"/",     "/wifi",    "/0wifi", "/wifisave", "/info",  "/param", "/paramsave",
                                             "/restart", "/exit", "/close",  "/erase",    "/status", "/update", "/u"};

bool addPortalPage(const char* path, const char* title, PortalPageHandler handler){
  if (activePortal != NULL || pageCount == kMaxPortalPages || path == NULL || path[0] != '/' || handler == NULL)
  {
    return false;
  }
  for (const char* reserved : kReservedPaths)
  {
    if (strcmp(path, reserved) == 0)
    {
      return false;
    }
  }
  pages[pageCount++] = {path, title, handler};
  return true;
}

void sendPortalPage(WebServer& server, const char* title, const String& body){
  String page = activePortal != NULL ? activePortal->getHTTPHead(title) : String();
  page += body;
  page += FPSTR(HTTP_BACKBTN);
  page += FPSTR(HTTP_END);
  server.send(200, "text/html", page);
}

// Runs each time WiFiManager creates its web server, before it adds its own pages.
static void registerPages(){
  for (int i = 0; i < pageCount; i++)
  {
    PortalPageHandler handler = pages[i].handler;
    activePortal->server->on(pages[i].path, [handler]() {
      handler(*activePortal->server);
    });
  }
}

// The menu buttons of the added pages, in WiFiManager's style.
static String pagesMenuHtml(){
  String html;
  for (int i = 0; i < pageCount; i++)
  {
    html += "<form action='";
    html += pages[i].path;
    html += "' method='get'><button>";
    html += pages[i].title;
    html += "</button></form><br/>\n";
  }
  return html;
}

// A Show Password checkbox for the password field with this id, like the one WiFiManager has for the Wi-Fi password.
static String showPasswordHtml(const char* id){
  String html = "<input type='checkbox' id='";
  html += id;
  html += "_show' onclick=\"var x=document.getElementById('";
  html += id;
  html += "');x.type=x.type==='password'?'text':'password'\"> <label for='";
  html += id;
  html += "_show'>Show Password</label><br/>";
  return html;
}

// Attributes of a setting's input field. A required field stops the browser from saving the form while it is empty.
static String inputAttributes(const BridgeSetting& setting){
  String attributes;
  if (setting.type == SettingPassword)
  {
    attributes += "type='password' ";
  }
  if (setting.required)
  {
    attributes += "required ";
  }
  if (setting.inputAttributes != NULL)
  {
    attributes += setting.inputAttributes;
  }
  return attributes;
}

void joinWifi(){
  // Everything the portal's fields point to is declared before the portal, so it outlives it.
  size_t count = settingCount();
  std::unique_ptr<String[]> attributes(new String[count]);
  std::unique_ptr<String[]> afterField(new String[count]);
  std::vector<std::unique_ptr<WiFiManagerParameter>> fields;      // one per setting, with its current value
  std::vector<std::unique_ptr<WiFiManagerParameter>> fieldExtras; // HTML after a field
  String menuHtml = pagesMenuHtml();
  BridgePortal portal;
  activePortal = &portal;

  for (size_t i = 0; i < count; i++)
  {
    const BridgeSetting& setting = settingAt(i);
    attributes[i] = inputAttributes(setting);
    const char* shown = setting.value;
    if (setting.type == SettingPassword && setting.value[0] != 0)
    {
      shown = kSavedPasswordMask;
    }
    fields.emplace_back(
        new WiFiManagerParameter(setting.key, setting.label, shown, setting.size - 1, attributes[i].c_str()));
    portal.addParameter(fields.back().get());

    if (setting.type == SettingPassword)
    {
      afterField[i] = showPasswordHtml(setting.key);
      fieldExtras.emplace_back(new WiFiManagerParameter(afterField[i].c_str()));
      portal.addParameter(fieldExtras.back().get());
    }
  }

  shouldSaveSettings = false;
  portal.setSaveConfigCallback([]() {
    trc(F("Should save config"));
    shouldSaveSettings = true;
  });
  // Saved without a Wi-Fi network, WiFiManager skips connecting, and with it the save callback: the page says
  // "Saved", but the portal stays open until it times out and the settings are lost. Then let the portal end
  // after the save, so the settings are saved and the board restarts on the saved network. Saved with a network,
  // nothing changes: when joining it fails, the portal stays open for another try.
  portal.setPreSaveConfigCallback([]() {
    activePortal->setBreakAfterConfig(activePortal->savingWithoutNetwork());
  });
  portal.setConfigPortalTimeout(PortalTimeoutSeconds);

  if (pageCount > 0)
  {
    portal.setWebServerCallback(registerPages);
    portal.setCustomMenuHTML(menuHtml.c_str());
    // WiFiManager's default menu, with the added pages after "Configure WiFi"
    std::vector<const char*> menu = {"wifi", "custom", "info", "exit", "sep", "update"};
    portal.setMenu(menu);
  }

  bool connected;
  if (requiredSettingsSet())
  {
    connected = portal.autoConnect(Hostname, PortalPassword);
  }
  else
  {
    // Keeps the saved Wi-Fi network: leave its fields empty in the portal to keep using it
    trc(F("A required setting is empty, opening the setup portal"));
    connected = portal.startConfigPortal(Hostname, PortalPassword);
  }
  activePortal = NULL;

  // The fields hold what the portal saved, or what they started with
  for (size_t i = 0; i < count; i++)
  {
    const BridgeSetting& setting = settingAt(i);
    const char* value = fields[i]->getValue();
    if (setting.type == SettingPassword && strcmp(value, kSavedPasswordMask) == 0)
    {
      continue;  // left as shown: keep the saved password
    }
    strlcpy(setting.value, value, setting.size);
  }
  // Without a required setting nothing is saved (only when the browser ignored the required fields)
  bool settingsComplete = requiredSettingsSet();
  if (shouldSaveSettings && settingsComplete)
  {
    trc(F("saving config"));
    saveSettings();
  }

  if (!connected)
  {
    // The portal timed out, or it was saved without a Wi-Fi network
    trc(F("Not connected to Wi-Fi, restarting"));
    digitalWrite(LED_BUILTIN, HIGH);
    delay(3000);
    // Reset and try again
    ESP.restart();
    delay(5000);
  }
  trc(F("connected...yeey :)"));

  if (!settingsComplete)
  {
    trc(F("A required setting is still empty, restarting into the setup portal"));
    delay(1000);
    ESP.restart();
  }
}
