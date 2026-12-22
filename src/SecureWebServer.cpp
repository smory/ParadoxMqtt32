#include "SecureWebServer.h"

#include "main.h"

// ---- TlsClient

bool TlsClient::begin(const TlsServerConfig& config, const NetworkClient& accepted) {
  stop();
  socket_ = accepted;
  if (!session_.begin(config, socket_.fd(), PortalTlsWriteTimeoutMs, PortalTlsWaitSliceMs))
  {
    socket_.stop();
    return false;
  }
  return true;
}

size_t TlsClient::write(uint8_t data) {
  return write(&data, 1);
}

size_t TlsClient::write(const uint8_t* data, size_t size) {
  return session_.write(data, size);
}

int TlsClient::available() {
  return session_.available();
}

int TlsClient::read() {
  uint8_t next;
  return session_.read(&next, 1) == 1 ? next : -1;
}

int TlsClient::read(uint8_t* buffer, size_t size) {
  return session_.read(buffer, size);
}

int TlsClient::peek() {
  return session_.peek();
}

void TlsClient::flush() {
  session_.flush();
}

void TlsClient::stop() {
  session_.end();
  socket_.stop();
}

// Connected while the connection is open, and after that for as long as something is left to read. available()
// also notices a browser that has gone.
uint8_t TlsClient::connected() {
  return session_.available() > 0 || session_.open();
}

// ---- SecureWebServer

bool SecureWebServer::beginSecure(mbedtls_x509_crt* certificate, mbedtls_pk_context* key) {
  if (!config_.begin(certificate, key, PortalTlsSessions))
  {
    return false;
  }
  begin();
  // Listening, or the port couldn't be opened: then HTTPS doesn't run, and the caller has to know
  return (bool)_server;
}

void SecureWebServer::handleClient() {
  if (_currentStatus == HC_NONE)
  {
    // The web server is free. Bring the next connection through the handshake before it gets it.
    if (state_ == State::Serving)
    {
      dropConnection();  // it gave the last one back without saying so: never wait on that one for good
    }
    if (state_ == State::Idle)
    {
      NetworkClient accepted = _server.accept();
      if (!accepted)
      {
        return;
      }
      if (!connection_.begin(config_, accepted))
      {
        return;  // no memory right now: the browser tries again
      }
      state_ = State::Handshake;
      handshakeStartedAt_ = millis();
    }
    if (state_ == State::Handshake)
    {
      TlsSession::Step step = connection_.handshake();
      if (step == TlsSession::Step::Again && millis() - handshakeStartedAt_ < PortalTlsHandshakeTimeoutMs)
      {
        return;
      }
      if (step != TlsSession::Step::Done)
      {
        // Not TLS, a browser that turned the certificate down, or one that takes too long
        dropConnection();
        return;
      }
      state_ = State::Ready;
    }
  }
  WebServer::handleClient();
}

void SecureWebServer::dropConnection() {
  connection_.stop();
  state_ = State::Idle;
}

NetworkClient& SecureWebServer::acceptClient() {
  // A browser that left right after the handshake (one that only wanted to see the certificate, for example)
  // is never handed over: the web server would take it for "no connection" and not give it back
  if (state_ != State::Ready || !connection_.connected())
  {
    dropConnection();
    return none_;
  }
  state_ = State::Serving;
  return connection_;
}

void SecureWebServer::closeClient() {
  dropConnection();
  WebServer::closeClient();
}
