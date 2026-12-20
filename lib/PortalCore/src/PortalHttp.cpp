#include "PortalHttp.h"

#include <string.h>

namespace portal {

bool cookieValue(const char* header, const char* name, char* out, size_t outSize) {
  if (header == NULL || outSize == 0) {
    return false;
  }
  out[0] = 0;
  size_t nameLength = strlen(name);
  const char* cookie = header;
  while (*cookie != 0) {
    while (*cookie == ' ' || *cookie == ';') {
      cookie++;
    }
    const char* end = strchr(cookie, ';');
    if (end == NULL) {
      end = cookie + strlen(cookie);
    }
    if (static_cast<size_t>(end - cookie) > nameLength && strncmp(cookie, name, nameLength) == 0 &&
        cookie[nameLength] == '=') {
      const char* value = cookie + nameLength + 1;
      size_t length = static_cast<size_t>(end - value);
      while (length > 0 && value[length - 1] == ' ') {
        length--;
      }
      if (length >= outSize) {
        return false;
      }
      memcpy(out, value, length);
      out[length] = 0;
      return true;
    }
    cookie = end;
  }
  return false;
}

static char lower(char c) {
  return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
}

bool hostMatches(const char* hostHeader, const char* const* hosts, size_t count) {
  if (hostHeader == NULL || hostHeader[0] == 0) {
    return false;
  }
  // Without the port. (An IPv6 address in brackets never matches: the portal has none.)
  const char* colon = strchr(hostHeader, ':');
  size_t length = colon != NULL ? static_cast<size_t>(colon - hostHeader) : strlen(hostHeader);
  for (size_t i = 0; i < count; i++) {
    const char* host = hosts[i];
    if (host == NULL || host[0] == 0 || strlen(host) != length) {
      continue;
    }
    size_t at = 0;
    while (at < length && lower(host[at]) == lower(hostHeader[at])) {
      at++;
    }
    if (at == length) {
      return true;
    }
  }
  return false;
}

}  // namespace portal
