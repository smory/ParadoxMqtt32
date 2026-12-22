// The core's web server over TLS: the portal's HTTPS (see PortalServers.h).
//
// The web server handles one connection at a time and hands it out as a NetworkClient. Here that client is a
// TLS connection (TlsSession.h) on the accepted socket, so everything the server reads and writes is encrypted,
// and the portal on top of it is the same as over HTTP.
//
// The TLS handshake is done before the web server sees the connection, a step with every handleClient(), so the
// bridge's main loop goes on while a browser takes its time.
#ifndef SECURE_WEB_SERVER_H
#define SECURE_WEB_SERVER_H

#include <WebServer.h>

#include "TlsSession.h"

// A TLS connection as the web server wants it.
class TlsClient : public NetworkClient {
 public:
  TlsClient() {}

  // Start TLS on an accepted connection, which is kept until stop(). False when there is no memory for it.
  bool begin(const TlsServerConfig& config, const NetworkClient& accepted);
  TlsSession::Step handshake() { return session_.handshake(); }

  size_t write(uint8_t data) override;
  size_t write(const uint8_t* data, size_t size) override;
  int available() override;
  int read() override;
  int read(uint8_t* buffer, size_t size) override;
  int peek() override;
  void flush() override;
  void stop() override;
  uint8_t connected() override;
  operator bool() override { return connected(); }
  // The socket's, so that the addresses of both ends can be asked for
  int fd() const override { return socket_.fd(); }

  using Print::write;

 private:
  TlsSession session_;
  NetworkClient socket_;  // the accepted connection: owns the socket
};

class SecureWebServer : public WebServer {
 public:
  explicit SecureWebServer(int port) : WebServer(port), state_(State::Idle), handshakeStartedAt_(0) {}

  // Start answering with this certificate and key (see TlsServerConfig::begin(): both must stay valid).
  // False when TLS can't be set up or the port can't be opened: then the server doesn't answer.
  bool beginSecure(mbedtls_x509_crt* certificate, mbedtls_pk_context* key);

  void handleClient() override;
  NetworkClient& client() override { return connection_; }

 protected:
  NetworkClient& acceptClient() override;
  void closeClient() override;

 private:
  enum class State {
    Idle,       // no connection
    Handshake,  // a connection is being encrypted
    Ready,      // ...and is ready for the web server
    Serving,    // the web server has it
  };

  void dropConnection();

  TlsServerConfig config_;
  TlsClient connection_;
  NetworkClient none_;  // what acceptClient() answers when there is no connection
  State state_;
  uint32_t handshakeStartedAt_;
};

#endif
