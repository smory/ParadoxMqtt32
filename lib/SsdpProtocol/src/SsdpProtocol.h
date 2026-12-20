// SSDP (UPnP discovery), so Windows and other UPnP clients list the bridge on the network.
// Same messages as the ESP32SSDP library the firmware used before (version 1.2.1), which newer Arduino cores
// can't build: replies to M-SEARCH for ssdp:all, upnp:rootdevice or the device type, ssdp:alive
// announcements, and the device description XML.
#ifndef SSDP_PROTOCOL_H
#define SSDP_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

namespace ssdp {

const uint16_t kPort = 1900;                                // multicast group 239.255.255.250
const uint8_t kMulticastAddress[4] = {239, 255, 255, 250};
const uint32_t kMaxAgeSeconds = 1200;     // CACHE-CONTROL max-age; the announcement is repeated this often
const uint32_t kMaxReplyDelayMs = 10000;  // a reply waits at most this long, whatever MX asks for

// The device as SSDP shows it. The strings must not need XML escaping.
struct Device {
  const char* uuid;             // without "uuid:" (see formatUuid)
  const char* deviceType;       // what searches can ask for, besides ssdp:all and upnp:rootdevice
  const char* friendlyName;
  const char* presentationUrl;
  const char* serialNumber;
  const char* modelName;
  const char* modelNumber;
  const char* modelUrl;
  const char* manufacturer;
  const char* manufacturerUrl;
  const char* serverName;       // first part of the SERVER header, for example "Arduino/1.0"
  const char* descriptionPath;  // path of the description on the HTTP server, without the leading "/"
  uint16_t httpPort;
};

// A search the device answers.
struct Search {
  char target[64];       // the request's ST, repeated in the reply
  char usnSuffix[72];    // "::upnp:rootdevice" or "::<device type>"
  uint32_t mxSeconds;    // the request's MX, 0 when missing
};

// UUID from the factory MAC address, the same as ESP32SSDP made: a fixed root, "00" and the last two MAC
// bytes in reverse order. out needs 37 bytes.
void formatUuid(char* out, size_t outSize, const uint8_t mac[6]);

// True for an M-SEARCH this device answers: "M-SEARCH * ..." whose ST is ssdp:all, upnp:rootdevice or the
// device type (ignoring case).
bool parseSearch(const char* packet, size_t length, const char* deviceType, Search& out);

// How long to wait before replying, from a random number: up to MX seconds, at most kMaxReplyDelayMs.
uint32_t replyDelayMs(uint32_t mxSeconds, uint32_t random);

// The message builders return the length, 0 if it didn't fit.

// Reply to a search (sent to the address and port the search came from).
size_t formatSearchReply(char* out, size_t outSize, const Device& device, const Search& search, const uint8_t ip[4]);

// ssdp:alive announcement for the root device (sent to the multicast group).
size_t formatAlive(char* out, size_t outSize, const Device& device, const uint8_t ip[4]);

// Device description XML (served at descriptionPath).
size_t formatDescription(char* out, size_t outSize, const Device& device, const uint8_t ip[4]);

}  // namespace ssdp

#endif
