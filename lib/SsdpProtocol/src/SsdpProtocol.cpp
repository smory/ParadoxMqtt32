#include "SsdpProtocol.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace ssdp {

static const char kUuidRoot[] = "38323636-4558-4dda-9188-cda0e6";
static const char kRootDevice[] = "upnp:rootdevice";

void formatUuid(char* out, size_t outSize, const uint8_t mac[6]) {
  snprintf(out, outSize, "%s00%02x%02x", kUuidRoot, mac[5], mac[4]);
}

static bool equalsIgnoreCase(const char* a, size_t aLength, const char* b) {
  size_t bLength = strlen(b);
  if (aLength != bLength) {
    return false;
  }
  for (size_t i = 0; i < aLength; i++) {
    if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) {
      return false;
    }
  }
  return true;
}

// A header line "Name: value": the value without surrounding spaces, or NULL when the name differs.
static const char* headerValue(const char* line, size_t length, const char* name, size_t& valueLength) {
  const char* colon = (const char*)memchr(line, ':', length);
  if (colon == NULL) {
    return NULL;
  }
  size_t nameLength = colon - line;
  while (nameLength > 0 && line[nameLength - 1] == ' ') {
    nameLength--;
  }
  if (!equalsIgnoreCase(line, nameLength, name)) {
    return NULL;
  }
  const char* value = colon + 1;
  const char* end = line + length;
  while (value < end && (*value == ' ' || *value == '\t')) {
    value++;
  }
  while (end > value && (end[-1] == ' ' || end[-1] == '\t')) {
    end--;
  }
  valueLength = end - value;
  return value;
}

bool parseSearch(const char* packet, size_t length, const char* deviceType, Search& out) {
  memset(&out, 0, sizeof(out));
  static const char kRequestLine[] = "M-SEARCH * ";
  if (length < sizeof(kRequestLine) - 1 || memcmp(packet, kRequestLine, sizeof(kRequestLine) - 1) != 0) {
    return false;
  }

  bool haveTarget = false;
  const char* end = packet + length;
  const char* line = packet;
  bool requestLine = true;
  while (line < end) {
    const char* lineEnd = line;
    while (lineEnd < end && *lineEnd != '\r' && *lineEnd != '\n') {
      lineEnd++;
    }
    size_t lineLength = lineEnd - line;
    if (!requestLine && lineLength == 0) {
      break;  // end of the headers
    }
    if (!requestLine) {
      size_t valueLength = 0;
      const char* value = headerValue(line, lineLength, "ST", valueLength);
      if (value != NULL) {
        // A longer target can't be one this device answers
        if (valueLength >= sizeof(out.target)) {
          return false;
        }
        memcpy(out.target, value, valueLength);
        out.target[valueLength] = 0;
        haveTarget = true;
      }
      value = headerValue(line, lineLength, "MX", valueLength);
      if (value != NULL) {
        char mx[12] = {0};
        memcpy(mx, value, valueLength < sizeof(mx) - 1 ? valueLength : sizeof(mx) - 1);
        out.mxSeconds = strtoul(mx, NULL, 10);
      }
    }
    requestLine = false;
    line = lineEnd;
    if (line < end && *line == '\r') {
      line++;
    }
    if (line < end && *line == '\n') {
      line++;
    }
  }

  if (!haveTarget) {
    return false;
  }
  if (strcmp(out.target, "ssdp:all") == 0 || strcmp(out.target, kRootDevice) == 0) {
    snprintf(out.usnSuffix, sizeof(out.usnSuffix), "::%s", kRootDevice);
    return true;
  }
  if (equalsIgnoreCase(out.target, strlen(out.target), deviceType)) {
    snprintf(out.usnSuffix, sizeof(out.usnSuffix), "::%s", deviceType);
    return true;
  }
  return false;
}

uint32_t replyDelayMs(uint32_t mxSeconds, uint32_t random) {
  if (mxSeconds == 0) {
    return 0;
  }
  uint32_t range = mxSeconds >= kMaxReplyDelayMs / 1000 ? kMaxReplyDelayMs : mxSeconds * 1000;
  return random % range;
}

static size_t finish(int length, char* out, size_t outSize) {
  if (length < 0 || (size_t)length >= outSize) {
    if (outSize > 0) {
      out[0] = 0;
    }
    return 0;
  }
  return length;
}

// The headers both messages share, after their first lines.
static size_t formatMessage(char* out, size_t outSize, const char* firstLines, const Device& device,
                            const char* usnSuffix, const char* targetHeader, const char* target, const uint8_t ip[4]) {
  int length = snprintf(out, outSize,
                        "%s"
                        "CACHE-CONTROL: max-age=%u\r\n"
                        "SERVER: %s UPNP/1.1 %s/%s\r\n"
                        "USN: uuid:%s%s\r\n"
                        "%s: %s\r\n"
                        "LOCATION: http://%u.%u.%u.%u:%u/%s\r\n"
                        "\r\n",
                        firstLines, (unsigned)kMaxAgeSeconds, device.serverName, device.modelName,
                        device.modelNumber, device.uuid, usnSuffix, targetHeader, target, (unsigned)ip[0],
                        (unsigned)ip[1], (unsigned)ip[2], (unsigned)ip[3], (unsigned)device.httpPort,
                        device.descriptionPath);
  return finish(length, out, outSize);
}

size_t formatSearchReply(char* out, size_t outSize, const Device& device, const Search& search, const uint8_t ip[4]) {
  return formatMessage(out, outSize, "HTTP/1.1 200 OK\r\nEXT:\r\n", device, search.usnSuffix, "ST", search.target, ip);
}

size_t formatAlive(char* out, size_t outSize, const Device& device, const uint8_t ip[4]) {
  return formatMessage(out, outSize, "NOTIFY * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nNTS: ssdp:alive\r\n", device,
                       "::upnp:rootdevice", "NT", kRootDevice, ip);
}

size_t formatDescription(char* out, size_t outSize, const Device& device, const uint8_t ip[4]) {
  int length = snprintf(out, outSize,
                        "<?xml version=\"1.0\"?>"
                        "<root xmlns=\"urn:schemas-upnp-org:device-1-0\">"
                        "<specVersion><major>1</major><minor>0</minor></specVersion>"
                        "<URLBase>http://%u.%u.%u.%u:%u/</URLBase>"
                        "<device>"
                        "<deviceType>urn:schemas-upnp-org:device:%s:1</deviceType>"
                        "<friendlyName>%s</friendlyName>"
                        "<presentationURL>%s</presentationURL>"
                        "<serialNumber>%s</serialNumber>"
                        "<modelName>%s</modelName>"
                        "<modelDescription></modelDescription>"
                        "<modelNumber>%s</modelNumber>"
                        "<modelURL>%s</modelURL>"
                        "<manufacturer>%s</manufacturer>"
                        "<manufacturerURL>%s</manufacturerURL>"
                        "<UDN>uuid:%s</UDN>"
                        "<serviceList></serviceList>"
                        "<iconList></iconList>"
                        "</device>"
                        "</root>\r\n"
                        "\r\n",
                        (unsigned)ip[0], (unsigned)ip[1], (unsigned)ip[2], (unsigned)ip[3], (unsigned)device.httpPort,
                        device.deviceType, device.friendlyName, device.presentationUrl, device.serialNumber,
                        device.modelName, device.modelNumber, device.modelUrl, device.manufacturer,
                        device.manufacturerUrl, device.uuid);
  return finish(length, out, outSize);
}

}  // namespace ssdp
