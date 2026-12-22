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

// The length of a Host header's host: without the port. (An IPv6 address in brackets never matches anything:
// the portal has none.)
static size_t hostLength(const char* hostHeader) {
  const char* colon = strchr(hostHeader, ':');
  return colon != NULL ? static_cast<size_t>(colon - hostHeader) : strlen(hostHeader);
}

static bool sameIgnoringCase(const char* a, const char* b, size_t length) {
  size_t at = 0;
  while (at < length && lower(a[at]) == lower(b[at])) {
    at++;
  }
  return at == length;
}

bool hostMatches(const char* hostHeader, const char* const* hosts, size_t count) {
  if (hostHeader == NULL || hostHeader[0] == 0) {
    return false;
  }
  size_t length = hostLength(hostHeader);
  for (size_t i = 0; i < count; i++) {
    const char* host = hosts[i];
    if (host == NULL || host[0] == 0 || strlen(host) != length) {
      continue;
    }
    if (sameIgnoringCase(host, hostHeader, length)) {
      return true;
    }
  }
  return false;
}

bool hostMatchesName(const char* hostHeader, const char* name, size_t nameLength) {
  if (hostHeader == NULL || name == NULL || nameLength == 0) {
    return false;
  }
  size_t length = hostLength(hostHeader);
  if (length == 0) {
    return false;
  }
  if (name[0] != '*') {
    return length == nameLength && sameIgnoringCase(hostHeader, name, length);
  }
  // "*.rest": a star for one whole label, before at least two more ("*.a.b": a dot inside the rest)
  if (nameLength < 5 || name[1] != '.' || memchr(name + 3, '.', nameLength - 4) == NULL) {
    return false;
  }
  bool numbersOnly = true;
  for (size_t i = 0; i < length; i++) {
    numbersOnly = numbersOnly && (hostHeader[i] == '.' || (hostHeader[i] >= '0' && hostHeader[i] <= '9'));
  }
  const char* dot = static_cast<const char*>(memchr(hostHeader, '.', length));
  if (numbersOnly || dot == NULL || dot == hostHeader) {
    return false;
  }
  // From the host's first dot on, it is the name from its dot on
  size_t rest = length - static_cast<size_t>(dot - hostHeader);
  return rest == nameLength - 1 && sameIgnoringCase(dot, name + 1, rest);
}

}  // namespace portal
