#include "TlsSession.h"

#include <errno.h>
#include <fcntl.h>
#include <mbedtls/net_sockets.h>
#include <new>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>

// The SDK's crypto library is prebuilt: make sure it has the server's side of TLS.
#if !defined(MBEDTLS_SSL_SRV_C) || !defined(MBEDTLS_SSL_CACHE_C)
#error "The SDK's crypto library was built without the TLS server or its session cache"
#endif

// What goes out in one piece at the most: about what fits in one packet on the network
static const size_t kOutSize = 1024;

// A fresh key for every connection (ECDHE), the data protected by AES-GCM. Every browser of the last ten years
// has these. Left out on purpose: key exchange with the certificate's RSA key itself (whoever gets the key
// later reads recorded traffic) and CBC ciphers.
static const int kCipherSuites[] = {
#if defined(MBEDTLS_SSL_PROTO_TLS1_3)
  MBEDTLS_TLS1_3_AES_128_GCM_SHA256,
  MBEDTLS_TLS1_3_AES_256_GCM_SHA384,
#endif
  MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,
  MBEDTLS_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,
  MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384,
  MBEDTLS_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384,
  0,
};

// ---- TlsServerConfig

TlsServerConfig::TlsServerConfig() : ready_(false) {
  mbedtls_ssl_config_init(&config_);
  mbedtls_ssl_cache_init(&cache_);
}

TlsServerConfig::~TlsServerConfig() {
  mbedtls_ssl_config_free(&config_);
  mbedtls_ssl_cache_free(&cache_);
}

bool TlsServerConfig::begin(mbedtls_x509_crt* certificate, mbedtls_pk_context* key, int sessions) {
  if (ready_ || certificate == NULL || key == NULL) {
    return false;
  }
  if (mbedtls_ssl_config_defaults(&config_, MBEDTLS_SSL_IS_SERVER, MBEDTLS_SSL_TRANSPORT_STREAM,
                                  MBEDTLS_SSL_PRESET_DEFAULT) != 0) {
    return false;
  }
  mbedtls_ssl_conf_min_tls_version(&config_, MBEDTLS_SSL_VERSION_TLS1_2);
  mbedtls_ssl_conf_ciphersuites(&config_, kCipherSuites);
  // Browsers show no certificate of their own: the portal password is what lets someone in
  mbedtls_ssl_conf_authmode(&config_, MBEDTLS_SSL_VERIFY_NONE);
  mbedtls_ssl_cache_set_max_entries(&cache_, sessions);
  mbedtls_ssl_conf_session_cache(&config_, &cache_, mbedtls_ssl_cache_get, mbedtls_ssl_cache_set);
  if (mbedtls_ssl_conf_own_cert(&config_, certificate, key) != 0) {
    return false;
  }
  ready_ = true;
  return true;
}

// ---- TlsSession

struct TlsSession::State {
  mbedtls_ssl_context ssl;
  size_t outUsed;
  uint8_t out[kOutSize];
};

TlsSession::TlsSession()
    : state_(NULL),
      socket_(-1),
      writeTimeoutMs_(0),
      waitSliceMs_(1),
      open_(false),
      peerClosed_(false),
      peeked_(-1),
      lastError_(0) {}

TlsSession::~TlsSession() {
  end();
}

bool TlsSession::begin(const TlsServerConfig& config, int socket, uint32_t writeTimeoutMs, uint32_t waitSliceMs) {
  end();
  lastError_ = 0;
  writeTimeoutMs_ = writeTimeoutMs;
  waitSliceMs_ = waitSliceMs > 0 ? waitSliceMs : 1;
  if (!config.ready() || socket < 0) {
    return false;
  }
  state_ = new (std::nothrow) State;
  if (state_ == NULL) {
    return false;
  }
  state_->outUsed = 0;
  mbedtls_ssl_init(&state_->ssl);
  socket_ = socket;
  // Nothing on this socket may wait: not for a browser that says nothing, and not for one that doesn't take
  // what is sent. (sendBytes() and receiveBytes() ask for that with every call too.)
  fcntl(socket_, F_SETFL, fcntl(socket_, F_GETFL, 0) | O_NONBLOCK);
  // Takes the memory for the two record buffers
  int result = mbedtls_ssl_setup(&state_->ssl, config.config());
  if (result != 0) {
    end();
    lastError_ = result;
    return false;
  }
  mbedtls_ssl_set_bio(&state_->ssl, this, sendBytes, receiveBytes, NULL);
  return true;
}

// The two functions the crypto library reaches the socket through. They never wait.
int TlsSession::sendBytes(void* context, const unsigned char* data, size_t size) {
  TlsSession* self = static_cast<TlsSession*>(context);
  int sent = ::send(self->socket_, data, size, MSG_DONTWAIT);
  if (sent >= 0) {
    return sent;
  }
  if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
    return MBEDTLS_ERR_SSL_WANT_WRITE;
  }
  return MBEDTLS_ERR_NET_SEND_FAILED;
}

int TlsSession::receiveBytes(void* context, unsigned char* data, size_t size) {
  TlsSession* self = static_cast<TlsSession*>(context);
  int received = ::recv(self->socket_, data, size, MSG_DONTWAIT);
  if (received > 0) {
    return received;
  }
  if (received == 0) {
    self->peerClosed_ = true;
    return 0;  // the library takes this as the end of the connection
  }
  if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
    return MBEDTLS_ERR_SSL_WANT_READ;
  }
  return MBEDTLS_ERR_NET_RECV_FAILED;
}

static bool wouldBlock(int result) {
  return result == MBEDTLS_ERR_SSL_WANT_READ || result == MBEDTLS_ERR_SSL_WANT_WRITE ||
         result == MBEDTLS_ERR_SSL_ASYNC_IN_PROGRESS || result == MBEDTLS_ERR_SSL_CRYPTO_IN_PROGRESS;
}

void TlsSession::closed(int error) {
  open_ = false;
  if (lastError_ == 0) {
    lastError_ = error;
  }
}

TlsSession::Step TlsSession::handshake() {
  if (state_ == NULL) {
    return Step::Failed;
  }
  if (open_) {
    return Step::Done;
  }
  int result = mbedtls_ssl_handshake(&state_->ssl);
  if (result == 0) {
    open_ = true;
    return Step::Done;
  }
  if (wouldBlock(result)) {
    return Step::Again;
  }
  closed(result);
  return Step::Failed;
}

// Wait until the socket can be written to (or read from), at most sliceMs. True when it can.
bool TlsSession::waitForSocket(bool toWrite, uint32_t sliceMs) {
  fd_set sockets;
  FD_ZERO(&sockets);
  FD_SET(socket_, &sockets);
  struct timeval timeout;
  timeout.tv_sec = sliceMs / 1000;
  timeout.tv_usec = (sliceMs % 1000) * 1000;
  return select(socket_ + 1, toWrite ? NULL : &sockets, toWrite ? &sockets : NULL, NULL, &timeout) > 0;
}

// Send data as TLS records, all of it. False when the connection closed, or the browser didn't take it in time.
bool TlsSession::send(const uint8_t* data, size_t size) {
  size_t sent = 0;
  uint32_t waited = 0;
  while (open_ && sent < size) {
    int result = mbedtls_ssl_write(&state_->ssl, data + sent, size - sent);
    if (result > 0) {
      sent += (size_t)result;
      waited = 0;
      continue;
    }
    if (!wouldBlock(result)) {
      closed(result != 0 ? result : MBEDTLS_ERR_NET_SEND_FAILED);
      break;
    }
    // The socket's buffer is full: the browser has to take some first. The time counts only while nothing
    // moves.
    if (waited >= writeTimeoutMs_) {
      closed(MBEDTLS_ERR_SSL_TIMEOUT);
      break;
    }
    if (!waitForSocket(result != MBEDTLS_ERR_SSL_WANT_READ, waitSliceMs_)) {
      waited += waitSliceMs_;
    }
  }
  return sent == size;
}

bool TlsSession::flush() {
  if (state_ == NULL || !open_) {
    return false;
  }
  size_t size = state_->outUsed;
  state_->outUsed = 0;
  return size == 0 || send(state_->out, size);
}

size_t TlsSession::write(const uint8_t* data, size_t size) {
  if (state_ == NULL || !open_) {
    return 0;
  }
  size_t taken = 0;
  while (taken < size) {
    size_t room = kOutSize - state_->outUsed;
    size_t part = size - taken < room ? size - taken : room;
    memcpy(state_->out + state_->outUsed, data + taken, part);
    state_->outUsed += part;
    taken += part;
    if (state_->outUsed == kOutSize && !flush()) {
      // What was taken into the last piece is lost with the connection
      return taken - part;
    }
  }
  return taken;
}

// Read what there is right now. 0: nothing. -1: closed.
int TlsSession::readNow(uint8_t* buffer, size_t size) {
  if (state_ == NULL || !open_) {
    return -1;
  }
  int result = mbedtls_ssl_read(&state_->ssl, buffer, size);
  if (result > 0) {
    return result;
  }
  if (wouldBlock(result)) {
    return 0;
  }
  // 0 is the end of the connection without a goodbye; the rest are the goodbye and errors
  closed(result != 0 ? result : MBEDTLS_ERR_SSL_CONN_EOF);
  return -1;
}

int TlsSession::available() {
  int pending = peeked_ >= 0 ? 1 : 0;
  if (state_ == NULL || !open_) {
    return pending;
  }
  size_t ready = mbedtls_ssl_get_bytes_avail(&state_->ssl);
  if (ready == 0) {
    // The browser is asked to speak: it should have everything said so far
    if (!flush()) {
      return pending;
    }
    // Takes in the next record, if one has arrived, without handing anything out
    int result = mbedtls_ssl_read(&state_->ssl, NULL, 0);
    ready = mbedtls_ssl_get_bytes_avail(&state_->ssl);
    if (result < 0 && !wouldBlock(result)) {
      closed(result);
    } else if (ready == 0 && peerClosed_) {
      closed(MBEDTLS_ERR_SSL_CONN_EOF);
    }
  }
  return pending + (int)ready;
}

int TlsSession::read(uint8_t* buffer, size_t size) {
  if (size == 0) {
    return 0;
  }
  int count = 0;
  if (peeked_ >= 0) {
    buffer[0] = (uint8_t)peeked_;
    peeked_ = -1;
    count = 1;
    if (size == 1) {
      return 1;
    }
  }
  int more = readNow(buffer + count, size - count);
  if (more > 0) {
    return count + more;
  }
  return count > 0 ? count : more;
}

int TlsSession::peek() {
  if (peeked_ < 0) {
    uint8_t next;
    if (readNow(&next, 1) == 1) {
      peeked_ = next;
    }
  }
  return peeked_;
}

void TlsSession::end() {
  if (state_ != NULL) {
    if (open_) {
      flush();
    }
    if (open_) {
      // The goodbye: without it a browser can't tell a complete page from one that was cut off. Once, without
      // waiting: the socket is closed next either way.
      mbedtls_ssl_close_notify(&state_->ssl);
    }
    mbedtls_ssl_free(&state_->ssl);
    delete state_;
    state_ = NULL;
  }
  socket_ = -1;
  open_ = false;
  peerClosed_ = false;
  peeked_ = -1;
}
