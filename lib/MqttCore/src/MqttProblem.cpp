#include "MqttProblem.h"

#include <stdio.h>

namespace mqttcore {

static void describeTlsProblem(int code, bool ownCertificate, char* out, size_t outSize) {
  switch (code) {
    case kTlsCertificateRefused:
      // The TLS client doesn't say which of the two it was
      snprintf(out, outSize, "%s",
               ownCertificate ? "The broker's certificate wasn't accepted: it isn't the certificate in the settings "
                                "(or signed by it), or it was made for another server name."
                              : "The broker's certificate wasn't accepted: it isn't signed by a public certificate "
                                "authority, or it was made for another server name.");
      break;
    case kTlsFatalAlert:
      snprintf(out, outSize, "The broker refused the encrypted connection. (It may ask for a client certificate, "
                             "which the bridge doesn't have.)");
      break;
    case kTlsNoCommonVersion:
    case kTlsHandshakeFailure:
      snprintf(out, outSize, "The broker and the bridge have no TLS version or cipher in common (the bridge "
                             "speaks TLS 1.2).");
      break;
    case kTlsConnectionEnded:
    case kTlsInvalidRecord:
    case kTlsUnexpectedMessage:
    case kTlsConnectionReset:
    case kTlsReceiveFailed:
      snprintf(out, outSize, "The server didn't answer as a TLS server. Is this the broker's port for encrypted "
                             "connections (usually 8883)?");
      break;
    case kTlsOutOfMemory:
      snprintf(out, outSize, "The bridge has too little free memory for an encrypted connection.");
      break;
    case kTlsNoAnswer:
      snprintf(out, outSize, "The server didn't answer on this port, or not in time.");
      break;
    default:
      snprintf(out, outSize, "The encrypted connection couldn't be set up (TLS error -0x%04X).",
               static_cast<unsigned>(-code));
      break;
  }
}

static void describeLoginProblem(int code, char* out, size_t outSize) {
  switch (code) {
    case kMqttNoAnswer:
      snprintf(out, outSize, "The broker didn't answer the MQTT login in time.");
      break;
    case kMqttBadProtocol:
      snprintf(out, outSize, "The broker doesn't speak the bridge's MQTT version (3.1.1).");
      break;
    case kMqttBadClientId:
      snprintf(out, outSize, "The broker didn't accept the bridge's client ID.");
      break;
    case kMqttUnavailable:
      snprintf(out, outSize, "The broker says it isn't available right now.");
      break;
    case kMqttBadCredentials:
      snprintf(out, outSize, "The broker didn't accept the user name or the password.");
      break;
    case kMqttUnauthorized:
      snprintf(out, outSize, "The broker doesn't let this user connect.");
      break;
    default:
      snprintf(out, outSize, "The MQTT login failed (state %d).", code);
      break;
  }
}

void describeConnectProblem(ConnectStep step, int code, bool ownCertificate, char* out, size_t outSize) {
  switch (step) {
    case ConnectStep::FindServer:
      snprintf(out, outSize, "The server's address wasn't found. Check its name, or use its IP address.");
      break;
    case ConnectStep::Open:
      snprintf(out, outSize, "The server didn't answer on this port.");
      break;
    case ConnectStep::Secure:
      describeTlsProblem(code, ownCertificate, out, outSize);
      break;
    case ConnectStep::LogIn:
      describeLoginProblem(code, out, outSize);
      break;
  }
}

}  // namespace mqttcore
