#include "SsdpResponder.h"

#include <WiFi.h>
#include <WiFiUdp.h>

#include <memory>

#include "Log.h"

// A search waiting for its reply (UPnP clients expect a random delay of up to MX seconds).
struct PendingReply {
  bool used;
  IPAddress address;
  uint16_t port;
  unsigned long queuedAt;
  uint32_t delayMs;
  ssdp::Search search;
};

static const int kReplySlots = 5;          // searches from more clients at once are dropped
static const int kMaxPacketsPerCall = 4;   // so a burst of multicast traffic can't hold up the main loop

static WiFiUDP udp;
static ssdp::Device ssdpDevice;
static bool started = false;
static unsigned long lastAliveMillis = 0;
static PendingReply pendingReplies[kReplySlots];

static void localIp(uint8_t ip[4]){
  IPAddress address = WiFi.localIP();
  for (int i = 0; i < 4; i++)
  {
    ip[i] = address[i];
  }
}

static void sendTo(IPAddress address, uint16_t port, const char* message, size_t length){
  if (length == 0)
  {
    return;
  }
  udp.beginPacket(address, port);
  udp.write((const uint8_t*)message, length);
  udp.endPacket();
}

static void sendAlive(){
  char message[512];
  uint8_t ip[4];
  localIp(ip);
  size_t length = ssdp::formatAlive(message, sizeof(message), ssdpDevice, ip);
  const uint8_t* group = ssdp::kMulticastAddress;
  sendTo(IPAddress(group[0], group[1], group[2], group[3]), ssdp::kPort, message, length);
  lastAliveMillis = millis();
}

// Clients often send each search several times: one reply per address and port, at the first search's time.
static void queueReply(IPAddress address, uint16_t port, const ssdp::Search& search){
  PendingReply* freeSlot = NULL;
  for (int i = 0; i < kReplySlots; i++)
  {
    PendingReply& slot = pendingReplies[i];
    if (slot.used && slot.address == address && slot.port == port)
    {
      slot.search = search;
      return;
    }
    if (!slot.used && freeSlot == NULL)
    {
      freeSlot = &slot;
    }
  }
  if (freeSlot == NULL)
  {
    trc(F("SSDP: too many searches at once, one dropped"));
    return;
  }
  freeSlot->used = true;
  freeSlot->address = address;
  freeSlot->port = port;
  freeSlot->queuedAt = millis();
  freeSlot->delayMs = ssdp::replyDelayMs(search.mxSeconds, esp_random());
  freeSlot->search = search;
}

static void sendDueReplies(){
  for (int i = 0; i < kReplySlots; i++)
  {
    PendingReply& slot = pendingReplies[i];
    if (!slot.used || millis() - slot.queuedAt < slot.delayMs)
    {
      continue;
    }
    char message[512];
    uint8_t ip[4];
    localIp(ip);
    size_t length = ssdp::formatSearchReply(message, sizeof(message), ssdpDevice, slot.search, ip);
    sendTo(slot.address, slot.port, message, length);
    slot.used = false;
  }
}

void startSsdp(const ssdp::Device& device){
  ssdpDevice = device;
  const uint8_t* group = ssdp::kMulticastAddress;
  if (!udp.beginMulticast(IPAddress(group[0], group[1], group[2], group[3]), ssdp::kPort))
  {
    trc(F("SSDP: can't join the multicast group"));
    return;
  }
  started = true;
  sendAlive();
}

void handleSsdp(){
  if (!started)
  {
    return;
  }
  for (int i = 0; i < kMaxPacketsPerCall && udp.parsePacket() > 0; i++)
  {
    char packet[768];
    int length = udp.read(packet, sizeof(packet));
    // Drop the rest of a longer packet: parsePacket() returns nothing while part of one is unread
    udp.flush();
    ssdp::Search search;
    if (length > 0 && ssdp::parseSearch(packet, length, ssdpDevice.deviceType, search))
    {
      queueReply(udp.remoteIP(), udp.remotePort(), search);
    }
  }
  sendDueReplies();
  if (millis() - lastAliveMillis >= ssdp::kMaxAgeSeconds * 1000UL)
  {
    sendAlive();
  }
}

String ssdpDescription(){
  if (!started)
  {
    return String();
  }
  std::unique_ptr<char[]> xml(new char[1536]);
  uint8_t ip[4];
  localIp(ip);
  if (ssdp::formatDescription(xml.get(), 1536, ssdpDevice, ip) == 0)
  {
    return String();
  }
  return String(xml.get());
}
