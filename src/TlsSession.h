// The server's side of TLS, for the portal's HTTPS (see SecureWebServer.h): what all connections share, and one
// connection on a socket that was accepted.
//
// Nothing in here waits for the browser. Every call does what can be done right now and says when it has to be
// called again, so a browser that is slow, or that connects and then says nothing, never holds up the bridge's
// main loop. The one thing that takes time is the handshake's own arithmetic: about half a second with an
// elliptic-curve key, more with an RSA key. The exception is write(), which waits a limited time for the
// browser to take what is sent.
//
// Uses the SDK's Mbed TLS and plain sockets, and nothing of the Arduino core.
#ifndef TLS_SESSION_H
#define TLS_SESSION_H

#include <mbedtls/pk.h>
#include <mbedtls/ssl.h>
#include <mbedtls/ssl_cache.h>
#include <mbedtls/x509_crt.h>
#include <stddef.h>
#include <stdint.h>

// What every connection of a server uses: its certificate and key, what it offers browsers, and the sessions it
// remembers.
class TlsServerConfig {
 public:
  TlsServerConfig();
  ~TlsServerConfig();
  TlsServerConfig(const TlsServerConfig&) = delete;
  TlsServerConfig& operator=(const TlsServerConfig&) = delete;

  // certificate: the server's own first, behind it those of the authorities that signed it. The certificate and
  // the key must stay valid as long as this object. sessions: how many TLS sessions are remembered, so that a
  // browser's next connection needs no full handshake. False when the crypto library refuses; psa_crypto_init()
  // must have been called.
  //
  // Offered: TLS 1.2 and later, and only cipher suites that agree on a fresh key for every connection (ECDHE)
  // and protect the data with AES-GCM. So a recording of the traffic can't be read later with the private key.
  bool begin(mbedtls_x509_crt* certificate, mbedtls_pk_context* key, int sessions);
  bool ready() const { return ready_; }
  const mbedtls_ssl_config* config() const { return &config_; }

 private:
  mbedtls_ssl_config config_;
  mbedtls_ssl_cache_context cache_;
  bool ready_;
};

class TlsSession {
 public:
  TlsSession();
  ~TlsSession();
  TlsSession(const TlsSession&) = delete;
  TlsSession& operator=(const TlsSession&) = delete;

  // Start on an accepted socket. The socket stays the caller's: close it after end(). writeTimeoutMs: how long
  // the browser gets to take what is sent to it (see write()); waitSliceMs: how often write() looks whether it
  // has. False when there is no memory for the connection (about 40 KB while it lasts).
  bool begin(const TlsServerConfig& config, int socket, uint32_t writeTimeoutMs, uint32_t waitSliceMs);

  enum class Step {
    Again,  // waiting for the browser: call again later
    Done,   // the connection is encrypted: read and write
    Failed,
  };
  // Do as much of the handshake as can be done now.
  Step handshake();

  // True from the end of the handshake until the connection is closed, by either side or by an error.
  bool open() const { return open_; }

  // Bytes that can be read now.
  int available();
  // Read up to size bytes. 0: nothing to read right now. -1: the connection is closed.
  int read(uint8_t* buffer, size_t size);
  // The next byte without taking it; -1 when there is none.
  int peek();

  // Send. Small pieces are collected and go out together: when enough has come together, before the next
  // read, and at flush() and end(). Waits for the browser to take what is sent, but no longer than the write
  // timeout while nothing moves; after that the connection counts as closed. Returns how much was taken: size,
  // or less when the connection closed.
  size_t write(const uint8_t* data, size_t size);
  // Send what was collected. False when the connection closed.
  bool flush();

  // Say goodbye to the browser (sending what was collected first) and free the connection's memory. Safe to
  // call at any time.
  void end();

  // The crypto library's code for what closed the connection; 0 for none.
  int lastError() const { return lastError_; }

 private:
  struct State;

  static int sendBytes(void* context, const unsigned char* data, size_t size);
  static int receiveBytes(void* context, unsigned char* data, size_t size);
  bool waitForSocket(bool toWrite, uint32_t sliceMs);
  bool send(const uint8_t* data, size_t size);
  int readNow(uint8_t* buffer, size_t size);
  void closed(int error);

  State* state_;  // the connection's memory, from begin() to end()
  int socket_;
  uint32_t writeTimeoutMs_;
  uint32_t waitSliceMs_;
  bool open_;
  bool peerClosed_;  // the browser has closed its end of the socket
  int peeked_;       // a byte that peek() read ahead; -1 for none
  int lastError_;
};

#endif
