#include "PortalAccess.h"

#include <stdio.h>
#include <string.h>

namespace portal {

Access resolveAccess(bool httpOn, bool httpsOn, bool httpsReady, bool setupMode) {
  Access access = {httpOn, httpsOn && httpsReady && !setupMode, AccessFallback::None};
  if (access.http) {
    return access;
  }
  // HTTP is switched off. It stays off only while the portal can be reached without it.
  if (!httpsOn) {
    access.fallback = AccessFallback::NothingOn;
  } else if (setupMode) {
    access.fallback = AccessFallback::SetupAccessPoint;
  } else if (!access.https) {
    access.fallback = AccessFallback::HttpsNotReady;
  }
  access.http = access.fallback != AccessFallback::None;
  return access;
}

const char* accessFallbackText(AccessFallback fallback) {
  switch (fallback) {
    case AccessFallback::NothingOn:
      return "The settings switch off both HTTP and HTTPS, so the portal answers over HTTP.";
    case AccessFallback::HttpsNotReady:
      return "HTTPS is switched on but can't run, so the portal answers over HTTP although that is switched off. "
             "See the certificate on the Settings page.";
    case AccessFallback::SetupAccessPoint:
      return "On its own access point the bridge answers over HTTP, although that is switched off: phones open "
             "the setup page only that way. On your network it is HTTPS only again.";
    case AccessFallback::None:
      break;
  }
  return NULL;
}

AccessProblem checkAccess(const AccessForm& form) {
  if (!form.httpOn && !form.httpsOn) {
    return AccessProblem::NothingOn;
  }
  if (form.httpsOn && !form.certificateAfterSave) {
    return AccessProblem::HttpsNeedsCertificate;
  }
  // HTTPS alone only when it is known to work: this form got here through it
  if (!form.httpOn && !form.overHttps) {
    return AccessProblem::HttpOffNeedsHttps;
  }
  // ...and with the certificate it will show: the way this form came says nothing about a new one
  if (!form.httpOn && form.newCertificate) {
    return AccessProblem::NewCertificateNeedsHttp;
  }
  return AccessProblem::None;
}

const char* accessProblemText(AccessProblem problem) {
  switch (problem) {
    case AccessProblem::NothingOn:
      return "Leave HTTP or HTTPS switched on: with both off, the portal couldn't be opened any more.";
    case AccessProblem::HttpsNeedsCertificate:
      return "HTTPS needs a certificate. Under \"HTTPS certificate\", let the bridge make one or use your own.";
    case AccessProblem::HttpOffNeedsHttps:
      return "Leave HTTP on for now. Switch it off from the portal opened at its https:// address: that shows "
             "that HTTPS works before it is the only way in.";
    case AccessProblem::NewCertificateNeedsHttp:
      return "Leave HTTP on while the certificate changes. Switch it off from the portal opened over HTTPS with "
             "the new certificate: that shows that it works.";
    case AccessProblem::None:
      break;
  }
  return NULL;
}

static bool isAlphanumeric(char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
}

bool portalLocation(bool encrypted, const char* host, const char* path, char* out, size_t outSize) {
  if (outSize > 0) {
    out[0] = 0;
  }
  if (host == NULL) {
    return false;
  }
  // Without the port: "name:80", "1.2.3.4:80" or "[::1]:80". An IPv6 address keeps its brackets.
  size_t hostLength;
  if (host[0] == '[') {
    const char* bracket = strchr(host, ']');
    hostLength = bracket != NULL ? static_cast<size_t>(bracket - host) + 1 : 0;
  } else {
    hostLength = strcspn(host, ":");
  }
  if (hostLength == 0) {
    return false;
  }
  // What goes into the answer's Location header is what a host name or a portal page's path is made of, and
  // nothing else: no line break could start a header of its own there
  for (size_t i = 0; i < hostLength; i++) {
    if (!isAlphanumeric(host[i]) && strchr(".-:[]", host[i]) == NULL) {
      return false;
    }
  }
  bool plainPath = path != NULL && path[0] == '/';
  for (const char* at = path; plainPath && *at != 0; at++) {
    plainPath = isAlphanumeric(*at) || strchr("/-_.", *at) != NULL;
  }
  if (!plainPath) {
    path = "/";
  }
  int length = snprintf(out, outSize, "%s://%.*s%s", encrypted ? "https" : "http", static_cast<int>(hostLength),
                        host, path);
  if (length < 0 || static_cast<size_t>(length) >= outSize) {
    if (outSize > 0) {
      out[0] = 0;
    }
    return false;
  }
  return true;
}

}  // namespace portal
