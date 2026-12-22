// Where a saved MQTT password may be sent.
//
// The portal never shows a saved password, and an empty password field keeps it. Without a rule, that would let
// anyone at the unlocked portal fetch it all the same: change the server to one of their own, keep the password,
// and the bridge delivers it there. So a kept password stays with the broker it was saved for: once a setting
// that decides where it goes has changed, the password has to be typed again (or removed).
//
// What decides where a password goes:
// - of the unencrypted connection: its server and port
// - of the encrypted connection: its server and port, and what the broker's certificate is checked against (the
//   certificates in the settings and the name expected in them), since changing those lets another server pass
//   as the broker
// - the choice to use the unencrypted connection's login for the encrypted one too
// Whether a connection is switched on doesn't count: otherwise the server could be changed while it is off, and
// the connection switched on afterwards. With one exception: switching the unencrypted connection on counts as
// a change. Its password then starts to cross the network in plain text, which it may never have done before
// (when it was only used for the encrypted connection).
//
// What the rule can't do: protect the unencrypted connection's password from someone on the network. While
// that connection is on, the password crosses the network in plain text with every login.
#ifndef MQTT_LOGIN_H
#define MQTT_LOGIN_H

namespace mqttcore {

// The settings that decide where the two logins go. No pointer is NULL; an empty server means "none".
struct LoginRoutes {
  bool plainOn;                // the unencrypted connection is switched on
  const char* plainServer;
  const char* plainPort;
  const char* tlsServer;
  const char* tlsPort;
  const char* tlsName;         // the name expected in the broker's certificate, "" for the server's
  const char* tlsCertificate;  // the certificate the broker's is checked against, "" for the public authorities
  bool tlsUsesPlainLogin;      // the encrypted connection logs in with the unencrypted connection's login
};

// True when, with the settings `next`, the unencrypted connection's saved password goes nowhere it couldn't go
// with the settings `saved`.
bool plainLoginStaysWithItsBrokers(const LoginRoutes& saved, const LoginRoutes& next);

// The same for the encrypted connection's own password.
bool tlsLoginStaysWithItsBroker(const LoginRoutes& saved, const LoginRoutes& next);

}  // namespace mqttcore

#endif
