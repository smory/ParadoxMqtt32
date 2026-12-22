// A server's certificate with its private key, for the portal's HTTPS: read from PEM text and checked, described,
// and made anew. Nothing is kept here; PortalCertificate.h does that.
//
// Uses the SDK's Mbed TLS (PSA Crypto), and nothing of the Arduino core. psa_crypto_init() must have been
// called (deviceCryptoBegin() does).
#ifndef TLS_IDENTITY_H
#define TLS_IDENTITY_H

#include <mbedtls/pk.h>
#include <mbedtls/x509_crt.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include <CertificateDates.h>

// The most certificates an identity can have: the server's own, and behind it those of the authorities that
// signed it
const size_t kMaxIdentityCertificates = 4;

enum class IdentityProblem {
  None,
  Certificate,          // the crypto library can't read the certificates
  TooManyCertificates,
  Key,                  // ...or the key
  KeyKind,              // a kind or size of key the bridge doesn't take
  KeyMismatch,          // the key isn't the first certificate's
  Usage,                // the certificate says it isn't for a TLS server
};

// A sentence for the user, NULL for None. Fits the portal's message.
const char* identityProblemText(IdentityProblem problem);

class TlsIdentity {
 public:
  TlsIdentity();
  ~TlsIdentity();
  TlsIdentity(const TlsIdentity&) = delete;
  TlsIdentity& operator=(const TlsIdentity&) = delete;

  // Read a certificate (PEM; behind it the authorities' that signed it, if any) and its private key (PEM, one
  // key and nothing else, without a passphrase). Taken are keys that an ESP32 can do a handshake with in about
  // a second: RSA of 2048 to 3072 bits, and the elliptic curves P-256 and P-384. And only a certificate that
  // may be used by a TLS server: with any other, the library refuses every handshake, and the bridge would only
  // find out when no browser gets through.
  IdentityProblem read(const char* certificatePem, const char* keyPem);
  void clear();
  bool ready() const { return ready_; }

  // True when the certificate is made for the name in a Host header ("name" or "name:443"): one of its DNS
  // names, as a browser reads them (see portal::hostMatchesName()). False while there is no certificate.
  bool madeFor(const char* hostHeader) const;

  // For TlsServerConfig::begin(): valid while this object is, and ready()
  mbedtls_x509_crt* certificate() { return &certificate_; }
  mbedtls_pk_context* key() { return &key_; }

 private:
  mbedtls_x509_crt certificate_;
  mbedtls_pk_context key_;
  bool ready_;
};

// What a certificate says about itself.
struct CertificateFacts {
  mqttcore::ValidityPeriod validity;
  char names[200];       // the names and addresses it is made for, with ", " between; "" when it names none
  char fingerprint[96];  // SHA-256 of the certificate, as browsers show it: "AB:CD:..."
};

// Describe the first certificate of PEM text. False when the crypto library can't read it.
bool describeCertificate(const char* certificatePem, CertificateFacts* facts);

// What a new certificate is made for.
struct CertificateRequest {
  const char* name;             // the server's name, as the certificate's subject
  const char* const* dnsNames;  // the names browsers reach the server by
  size_t dnsNameCount;
  const uint8_t (*addresses)[4];  // ...and its IPv4 addresses
  size_t addressCount;
  time_t now;                   // the time now; the certificate is valid from the day before
  int days;                     // ...for this many days, counted from then
};

// Make a new key (elliptic curve P-256) and a certificate for it, signed with the key itself. Both come out as
// PEM text. The certificate is one for a server and nothing else: it can't sign other certificates, so whoever
// gets the key can pose as this server only, also on a device that trusts the certificate. False when the
// crypto library fails or a buffer is too small (1,500 bytes hold the certificate, 400 the key).
bool makeSelfSignedCertificate(const CertificateRequest& request, char* certificatePem, size_t certificateSize,
                               char* keyPem, size_t keySize);

#endif
