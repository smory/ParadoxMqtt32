#include "MqttLogin.h"

#include <string.h>

namespace mqttcore {

static bool same(const char* a, const char* b) {
  return strcmp(a, b) == 0;
}

static bool hasPlainBroker(const LoginRoutes& routes) {
  return routes.plainServer[0] != 0;
}

static bool hasTlsBroker(const LoginRoutes& routes) {
  return routes.tlsServer[0] != 0;
}

static bool samePlainBroker(const LoginRoutes& a, const LoginRoutes& b) {
  return same(a.plainServer, b.plainServer) && same(a.plainPort, b.plainPort);
}

static bool sameTlsBroker(const LoginRoutes& a, const LoginRoutes& b) {
  return same(a.tlsServer, b.tlsServer) && same(a.tlsPort, b.tlsPort) && same(a.tlsName, b.tlsName) &&
         same(a.tlsCertificate, b.tlsCertificate);
}

bool plainLoginStaysWithItsBrokers(const LoginRoutes& saved, const LoginRoutes& next) {
  // An encrypted broker never stands in for an unencrypted one, also not with the same server and port: the
  // password would then cross the network in plain text
  if (hasPlainBroker(next) && !(hasPlainBroker(saved) && samePlainBroker(saved, next))) {
    return false;
  }
  // Switched on now: from here on it crosses the network in plain text
  if (hasPlainBroker(next) && next.plainOn && !saved.plainOn) {
    return false;
  }
  if (hasTlsBroker(next) && next.tlsUsesPlainLogin &&
      !(hasTlsBroker(saved) && saved.tlsUsesPlainLogin && sameTlsBroker(saved, next))) {
    return false;
  }
  return true;
}

bool tlsLoginStaysWithItsBroker(const LoginRoutes& saved, const LoginRoutes& next) {
  if (!hasTlsBroker(next) || next.tlsUsesPlainLogin) {
    return true;  // it isn't sent anywhere
  }
  return hasTlsBroker(saved) && !saved.tlsUsesPlainLogin && sameTlsBroker(saved, next);
}

}  // namespace mqttcore
