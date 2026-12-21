// What to tell the user when a connection to a broker fails: a sentence for the portal's Status page.
#ifndef MQTT_PROBLEM_H
#define MQTT_PROBLEM_H

#include <stddef.h>

namespace mqttcore {

// The step of a connection try that failed.
enum class ConnectStep {
  FindServer,  // looking up the server's address
  Open,        // opening the connection to the server and port
  Secure,      // the TLS handshake, in which the bridge checks the broker's certificate
  LogIn,       // the MQTT login
};

// Error codes of the SDK's TLS library (Mbed TLS) that get a sentence of their own. src/Mqtt.cpp checks that
// they are the library's values.
const int kTlsCertificateRefused = -0x2700;  // MBEDTLS_ERR_X509_CERT_VERIFY_FAILED
const int kTlsFatalAlert = -0x7780;          // MBEDTLS_ERR_SSL_FATAL_ALERT_MESSAGE
const int kTlsNoCommonVersion = -0x6E80;     // MBEDTLS_ERR_SSL_BAD_PROTOCOL_VERSION
const int kTlsHandshakeFailure = -0x6E00;    // MBEDTLS_ERR_SSL_HANDSHAKE_FAILURE
const int kTlsConnectionEnded = -0x7280;     // MBEDTLS_ERR_SSL_CONN_EOF
const int kTlsInvalidRecord = -0x7200;       // MBEDTLS_ERR_SSL_INVALID_RECORD
const int kTlsUnexpectedMessage = -0x7700;   // MBEDTLS_ERR_SSL_UNEXPECTED_MESSAGE
const int kTlsConnectionReset = -0x0050;     // MBEDTLS_ERR_NET_CONN_RESET
const int kTlsReceiveFailed = -0x004C;       // MBEDTLS_ERR_NET_RECV_FAILED
const int kTlsOutOfMemory = -141;            // PSA_ERROR_INSUFFICIENT_MEMORY
// What the TLS client reports when the server didn't answer in time (to the connection or during the handshake).
const int kTlsNoAnswer = -1;

// States of the MQTT client (PubSubClient) after a failed login.
const int kMqttNoAnswer = -4;        // MQTT_CONNECTION_TIMEOUT
const int kMqttBadProtocol = 1;      // MQTT_CONNECT_BAD_PROTOCOL
const int kMqttBadClientId = 2;      // MQTT_CONNECT_BAD_CLIENT_ID
const int kMqttUnavailable = 3;      // MQTT_CONNECT_UNAVAILABLE
const int kMqttBadCredentials = 4;   // MQTT_CONNECT_BAD_CREDENTIALS
const int kMqttUnauthorized = 5;     // MQTT_CONNECT_UNAUTHORIZED

// A sentence that says what went wrong and, where it helps, what to look at.
// code: for Secure the TLS library's error, for LogIn the MQTT client's state; not used for the other steps.
// ownCertificate: the broker's certificate is checked against one from the settings (not the public authorities).
void describeConnectProblem(ConnectStep step, int code, bool ownCertificate, char* out, size_t outSize);

}  // namespace mqttcore

#endif
