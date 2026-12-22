#include "WifiLink.h"

#include <DNSServer.h>
#include <WiFi.h>
#include <esp_wifi.h>

#include <new>

#include <PortalText.h>

#include "Log.h"
#include "main.h"

static const size_t kMaxNetworksFound = 12;

static DNSServer dnsServer;
static bool setupMode = false;
static portal::WifiNetwork* networksFound = NULL;
static size_t networksFoundCount = 0;

struct NextNetwork {
  char ssid[33];
  char password[65];
};
static NextNetwork* nextNetwork = NULL;

void savedWifiNetwork(char* out, size_t outSize){
  out[0] = 0;
  wifi_config_t config;
  if (esp_wifi_get_config(WIFI_IF_STA, &config) != ESP_OK)
  {
    return;
  }
  // A 32-character name fills the driver's field, with no terminating zero
  char ssid[sizeof(config.sta.ssid) + 1];
  memcpy(ssid, config.sta.ssid, sizeof(config.sta.ssid));
  ssid[sizeof(config.sta.ssid)] = 0;
  strlcpy(out, ssid, outSize);
}

bool wifiNetworkSaved(){
  char ssid[33];
  savedWifiNetwork(ssid, sizeof(ssid));
  return ssid[0] != 0;
}

bool joinSavedWifi(uint32_t timeoutMs){
  // When joining fails, the Wi-Fi library tries again by itself, except after a refused password. On a weak
  // signal a right password is sometimes refused too, so start it again then.
  static const uint32_t kBeginAgainMs = 5000;
  uint32_t start = millis();
  uint32_t lastBegin = start;
  WiFi.begin();
  while (WiFi.status() != WL_CONNECTED && millis() - start < timeoutMs)
  {
    delay(100);
    if (WiFi.status() == WL_CONNECT_FAILED && millis() - lastBegin > kBeginAgainMs)
    {
      lastBegin = millis();
      WiFi.begin();
    }
  }
  return WiFi.status() == WL_CONNECTED;
}

void setWifiNetworkForNextStart(const char* ssid, const char* password){
  if (nextNetwork == NULL)
  {
    nextNetwork = new (std::nothrow) NextNetwork;
  }
  if (nextNetwork != NULL)
  {
    strlcpy(nextNetwork->ssid, ssid, sizeof(nextNetwork->ssid));
    strlcpy(nextNetwork->password, password, sizeof(nextNetwork->password));
  }
}

void writeWifiNetworkForNextStart(){
  if (nextNetwork == NULL)
  {
    return;
  }
  // Stores the network without joining it
  WiFi.begin(nextNetwork->ssid, nextNetwork->password[0] != 0 ? nextNetwork->password : NULL, 0, NULL, false);
  portal::wipe(nextNetwork, sizeof(*nextNetwork));
  delete nextNetwork;
  nextNetwork = NULL;
}

void forgetWifiNetworkForNextStart(){
  if (nextNetwork != NULL)
  {
    portal::wipe(nextNetwork, sizeof(*nextNetwork));
    delete nextNetwork;
    nextNetwork = NULL;
  }
}

void startSetupAccessPoint(){
  // Stop trying to join the saved network: while the radio hops channels looking for it, the access point
  // answers badly. The station side stays on (idle) for the search for networks.
  WiFi.setAutoReconnect(false);
  WiFi.disconnect(false, false);
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(Hostname, AccessPointPassword);
  dnsServer.setErrorReplyCode(DNSReplyCode::NoError);
  dnsServer.start(53, "*", WiFi.softAPIP());
  setupMode = true;
}

bool inSetupMode(){
  return setupMode;
}

void searchWifiNetworks(){
  forgetWifiNetworksFound();
  networksFound = new (std::nothrow) portal::WifiNetwork[kMaxNetworksFound];
  if (networksFound == NULL)
  {
    return;
  }
  // Strongest first. Several access points of one network show up once each: keep the strongest.
  int16_t count = WiFi.scanNetworks();
  for (int16_t i = 0; i < count && networksFoundCount < kMaxNetworksFound; i++)
  {
    String ssid = WiFi.SSID(i);
    if (ssid.length() == 0 || ssid.length() > 32)
    {
      continue;  // hidden network
    }
    bool known = false;
    for (size_t j = 0; j < networksFoundCount; j++)
    {
      known = known || ssid == networksFound[j].ssid;
    }
    if (known)
    {
      continue;
    }
    portal::WifiNetwork& network = networksFound[networksFoundCount++];
    strlcpy(network.ssid, ssid.c_str(), sizeof(network.ssid));
    int32_t rssi = WiFi.RSSI(i);
    network.rssi = (int8_t)(rssi < -127 ? -127 : rssi > 0 ? 0 : rssi);
    network.secured = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
  }
  WiFi.scanDelete();
}

const portal::WifiNetwork* wifiNetworksFound(size_t* count){
  *count = networksFoundCount;
  return networksFound;
}

void forgetWifiNetworksFound(){
  delete[] networksFound;
  networksFound = NULL;
  networksFoundCount = 0;
}
