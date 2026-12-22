#include "TlsIdentity.h"

#include <mbedtls/asn1.h>
#include <mbedtls/md.h>
#include <mbedtls/oid.h>
#include <mbedtls/x509.h>
#include <memory>
#include <new>
#include <psa/crypto.h>
#include <stdio.h>
#include <string.h>

#include <PortalHttp.h>

// The SDK's crypto library is prebuilt: make sure it has what is used here.
#if !defined(MBEDTLS_X509_CRT_WRITE_C) || !defined(MBEDTLS_PK_WRITE_C) || !defined(MBEDTLS_PEM_WRITE_C) || \
    !defined(PSA_WANT_ALG_ECDSA) || !defined(PSA_WANT_ECC_SECP_R1_256)
#error "The SDK's crypto library was built without certificate writing or ECDSA on P-256"
#endif

static const size_t kFingerprintSize = 32;  // SHA-256

// ---- TlsIdentity

TlsIdentity::TlsIdentity() : ready_(false) {
  mbedtls_x509_crt_init(&certificate_);
  mbedtls_pk_init(&key_);
}

TlsIdentity::~TlsIdentity() {
  clear();
}

void TlsIdentity::clear() {
  mbedtls_x509_crt_free(&certificate_);
  mbedtls_pk_free(&key_);
  mbedtls_x509_crt_init(&certificate_);
  mbedtls_pk_init(&key_);
  ready_ = false;
}

// Keys an ESP32 does a handshake with in about a second.
static bool keyKindTaken(const mbedtls_pk_context& key) {
  psa_key_type_t type = mbedtls_pk_get_key_type(&key);
  size_t bits = mbedtls_pk_get_bitlen(&key);
  if (PSA_KEY_TYPE_IS_RSA(type)) {
    return bits >= 2048 && bits <= 3072;
  }
  if (PSA_KEY_TYPE_IS_ECC_KEY_PAIR(type)) {
    return PSA_KEY_TYPE_ECC_GET_FAMILY(type) == PSA_ECC_FAMILY_SECP_R1 && (bits == 256 || bits == 384);
  }
  return false;
}

// True when the private key is the one of the certificate's public key: both write the same public key.
//
// Not with the library's own mbedtls_pk_check_pair(): in Mbed TLS 4.1.1 it says no to every RSA key that came
// in PKCS#8 form ("BEGIN PRIVATE KEY"), which is how openssl writes keys.
static bool keyBelongsTo(const mbedtls_pk_context& certificateKey, const mbedtls_pk_context& key) {
  static const size_t kSize = 640;  // the public key of a 3072-bit RSA key takes 422 bytes
  std::unique_ptr<unsigned char[]> fromCertificate(new (std::nothrow) unsigned char[kSize]);
  std::unique_ptr<unsigned char[]> fromKey(new (std::nothrow) unsigned char[kSize]);
  if (fromCertificate == NULL || fromKey == NULL) {
    return false;
  }
  // Each is written at the end of its buffer
  int certificateLength = mbedtls_pk_write_pubkey_der(&certificateKey, fromCertificate.get(), kSize);
  int keyLength = mbedtls_pk_write_pubkey_der(&key, fromKey.get(), kSize);
  return certificateLength > 0 && certificateLength == keyLength &&
         memcmp(fromCertificate.get() + kSize - certificateLength, fromKey.get() + kSize - keyLength,
                (size_t)keyLength) == 0;
}

IdentityProblem TlsIdentity::read(const char* certificatePem, const char* keyPem) {
  clear();
  IdentityProblem problem = IdentityProblem::None;
  // The lengths count the terminating zero: that is how the library knows it is PEM text
  if (mbedtls_x509_crt_parse(&certificate_, (const unsigned char*)certificatePem, strlen(certificatePem) + 1) != 0) {
    problem = IdentityProblem::Certificate;
  }
  size_t count = 0;
  for (const mbedtls_x509_crt* at = &certificate_; problem == IdentityProblem::None && at != NULL; at = at->next) {
    count++;
  }
  if (problem == IdentityProblem::None && count > kMaxIdentityCertificates) {
    problem = IdentityProblem::TooManyCertificates;
  }
  if (problem == IdentityProblem::None &&
      mbedtls_pk_parse_key(&key_, (const unsigned char*)keyPem, strlen(keyPem) + 1, NULL, 0) != 0) {
    problem = IdentityProblem::Key;
  }
  if (problem == IdentityProblem::None && !keyKindTaken(key_)) {
    problem = IdentityProblem::KeyKind;
  }
  if (problem == IdentityProblem::None && !keyBelongsTo(certificate_.pk, key_)) {
    problem = IdentityProblem::KeyMismatch;
  }
  // What the certificate says it is for, where it says so: signing (every handshake the bridge offers signs
  // with the key) and proving who a server is. Both checks pass a certificate that doesn't say.
  if (problem == IdentityProblem::None &&
      (mbedtls_x509_crt_check_key_usage(&certificate_, MBEDTLS_X509_KU_DIGITAL_SIGNATURE) != 0 ||
       mbedtls_x509_crt_check_extended_key_usage(&certificate_, MBEDTLS_OID_SERVER_AUTH,
                                                 MBEDTLS_OID_SIZE(MBEDTLS_OID_SERVER_AUTH)) != 0)) {
    problem = IdentityProblem::Usage;
  }
  if (problem != IdentityProblem::None) {
    clear();
    return problem;
  }
  ready_ = true;
  return IdentityProblem::None;
}

const char* identityProblemText(IdentityProblem problem) {
  switch (problem) {
    case IdentityProblem::Certificate:
      return "The certificate can't be read. Copy the whole PEM text again.";
    case IdentityProblem::TooManyCertificates:
      return "Too many certificates: the bridge's own and at most three of the authorities that signed it.";
    case IdentityProblem::Key:
      return "The private key can't be read. Copy the whole PEM text again, without a passphrase.";
    case IdentityProblem::KeyKind:
      return "The key must be RSA with 2048 to 3072 bits or elliptic curve P-256 or P-384: others take the "
             "bridge too long.";
    case IdentityProblem::KeyMismatch:
      return "The private key isn't the certificate's. With several certificates, the bridge's own comes first.";
    case IdentityProblem::Usage:
      return "The certificate isn't one for a server: its key usage must allow digital signatures, its extended "
             "key usage server authentication.";
    case IdentityProblem::None:
      break;
  }
  return NULL;
}

// ---- Describing a certificate

static mqttcore::Moment toMoment(const mbedtls_x509_time& time) {
  mqttcore::Moment moment = {time.year, time.mon, time.day, time.hour, time.min, time.sec};
  return moment;
}

// Add a name to the list, with ", " before it when it isn't the first. A name that doesn't fit is left out.
static void addName(char* names, size_t size, const char* name, size_t length) {
  size_t used = strlen(names);
  size_t needed = length + (used > 0 ? 2 : 0);
  if (length == 0 || used + needed >= size) {
    return;
  }
  if (used > 0) {
    memcpy(names + used, ", ", 2);
    used += 2;
  }
  memcpy(names + used, name, length);
  names[used + length] = 0;
}

// Go through what a certificate is made for (its subject alternative names): use(type, value) gets each DNS
// name and IPv4 address, until it returns true. True when one did.
template <typename Use>
static bool anyName(const mbedtls_x509_crt& certificate, Use use) {
  bool found = false;
  for (const mbedtls_x509_sequence* entry = &certificate.subject_alt_names;
       !found && entry != NULL && entry->buf.p != NULL; entry = entry->next) {
    mbedtls_x509_subject_alternative_name name;
    memset(&name, 0, sizeof(name));
    if (mbedtls_x509_parse_subject_alt_name(&entry->buf, &name) != 0) {
      continue;  // a kind of name the library doesn't know
    }
    const mbedtls_x509_buf& value = name.san.unstructured_name;
    if (name.type == MBEDTLS_X509_SAN_DNS_NAME || (name.type == MBEDTLS_X509_SAN_IP_ADDRESS && value.len == 4)) {
      found = use(name.type, value);
    }
    mbedtls_x509_free_subject_alt_name(&name);
  }
  return found;
}

static void readNames(const mbedtls_x509_crt& certificate, char* names, size_t size) {
  names[0] = 0;
  anyName(certificate, [names, size](int type, const mbedtls_x509_buf& value) {
    if (type == MBEDTLS_X509_SAN_DNS_NAME) {
      addName(names, size, (const char*)value.p, value.len);
    } else {
      char address[16];
      int length = snprintf(address, sizeof(address), "%u.%u.%u.%u", value.p[0], value.p[1], value.p[2], value.p[3]);
      addName(names, size, address, (size_t)length);
    }
    return false;  // all of them
  });
}

bool TlsIdentity::madeFor(const char* hostHeader) const {
  // Its DNS names only. An address it is made for is of no use here: the bridge's own address is known without
  // the certificate, and no request reaches the bridge at another.
  return ready_ && anyName(certificate_, [hostHeader](int type, const mbedtls_x509_buf& value) {
    return type == MBEDTLS_X509_SAN_DNS_NAME &&
           portal::hostMatchesName(hostHeader, (const char*)value.p, value.len);
  });
}

static bool readFingerprint(const mbedtls_x509_crt& certificate, char* out, size_t outSize) {
  uint8_t hash[kFingerprintSize];
  size_t hashSize = 0;
  out[0] = 0;
  if (outSize < 3 * kFingerprintSize ||
      psa_hash_compute(PSA_ALG_SHA_256, certificate.raw.p, certificate.raw.len, hash, sizeof(hash), &hashSize) !=
          PSA_SUCCESS ||
      hashSize != sizeof(hash)) {
    return false;
  }
  for (size_t i = 0; i < sizeof(hash); i++) {
    snprintf(out + 3 * i, 4, i + 1 < sizeof(hash) ? "%02X:" : "%02X", hash[i]);
  }
  return true;
}

bool describeCertificate(const char* certificatePem, CertificateFacts* facts) {
  // Not on the stack (over a kilobyte): this runs deep inside a request to the portal
  std::unique_ptr<mbedtls_x509_crt> chain(new (std::nothrow) mbedtls_x509_crt);
  if (chain == NULL) {
    return false;
  }
  mbedtls_x509_crt_init(chain.get());
  bool readable =
      mbedtls_x509_crt_parse(chain.get(), (const unsigned char*)certificatePem, strlen(certificatePem) + 1) == 0;
  if (readable) {
    facts->validity = {toMoment(chain->valid_from), toMoment(chain->valid_to)};
    readNames(*chain, facts->names, sizeof(facts->names));
    readable = readFingerprint(*chain, facts->fingerprint, sizeof(facts->fingerprint));
  }
  mbedtls_x509_crt_free(chain.get());
  return readable;
}

// ---- Making a certificate

// A new P-256 key.
static bool makeKey(mbedtls_pk_context* key) {
  psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
  // Exportable: the key is copied out of the key store here, and kept sealed in a file (PortalCertificate.h)
  psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_SIGN_HASH | PSA_KEY_USAGE_VERIFY_HASH | PSA_KEY_USAGE_EXPORT);
  psa_set_key_algorithm(&attributes, PSA_ALG_ECDSA(PSA_ALG_ANY_HASH));
  psa_set_key_type(&attributes, PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_SECP_R1));
  psa_set_key_bits(&attributes, 256);
  mbedtls_svc_key_id_t id = MBEDTLS_SVC_KEY_ID_INIT;
  if (psa_generate_key(&attributes, &id) != PSA_SUCCESS) {
    return false;
  }
  bool copied = mbedtls_pk_copy_from_psa(id, key) == 0;
  psa_destroy_key(id);
  return copied;
}

// "20261222103000": a time as certificates write it (UTC).
static bool certificateTime(time_t time, char* out, size_t outSize) {
  struct tm utc;
  return gmtime_r(&time, &utc) != NULL && strftime(out, outSize, "%Y%m%d%H%M%S", &utc) == 14;
}

namespace {
// What making a certificate works with. Kept off the stack (about two kilobytes): this runs deep inside a
// request to the portal.
struct CertificateWork {
  static const size_t kMaxNames = 8;

  mbedtls_pk_context key;
  mbedtls_x509write_cert writer;
  mbedtls_x509_san_list names[kMaxNames];
  mbedtls_asn1_sequence serverUse;
};
}  // namespace

bool makeSelfSignedCertificate(const CertificateRequest& request, char* certificatePem, size_t certificateSize,
                               char* keyPem, size_t keySize) {
  static const time_t kDay = 24 * 60 * 60;
  size_t nameCount = request.dnsNameCount + request.addressCount;
  std::unique_ptr<CertificateWork> work(new (std::nothrow) CertificateWork);
  if (work == NULL || nameCount == 0 || nameCount > CertificateWork::kMaxNames || request.days <= 0 ||
      certificateSize == 0 || keySize == 0) {
    return false;
  }

  char subject[80];
  char notBefore[16];
  char notAfter[16];
  uint8_t serial[16];
  // From the day before: a browser whose clock is a little behind still takes it. That day counts: from
  // start to end the certificate is valid for no longer than asked for.
  time_t from = request.now - kDay;
  bool ready = snprintf(subject, sizeof(subject), "CN=%s", request.name) < (int)sizeof(subject) &&
               certificateTime(from, notBefore, sizeof(notBefore)) &&
               certificateTime(from + (time_t)request.days * kDay, notAfter, sizeof(notAfter)) &&
               psa_generate_random(serial, sizeof(serial)) == PSA_SUCCESS;
  serial[0] = (serial[0] & 0x7F) | 0x40;  // a positive number of full length

  // The names browsers check the certificate against
  mbedtls_x509_san_list* names = work->names;
  memset(names, 0, sizeof(work->names));
  for (size_t i = 0; i < request.dnsNameCount; i++) {
    names[i].node.type = MBEDTLS_X509_SAN_DNS_NAME;
    names[i].node.san.unstructured_name.p = (unsigned char*)request.dnsNames[i];
    names[i].node.san.unstructured_name.len = strlen(request.dnsNames[i]);
  }
  for (size_t i = 0; i < request.addressCount; i++) {
    mbedtls_x509_san_list& name = names[request.dnsNameCount + i];
    name.node.type = MBEDTLS_X509_SAN_IP_ADDRESS;
    name.node.san.unstructured_name.p = (unsigned char*)request.addresses[i];
    name.node.san.unstructured_name.len = 4;
  }
  // The library writes the list back to front: linked from the last to the first, the certificate has the
  // names in the order they were asked for
  for (size_t i = nameCount - 1; i > 0; i--) {
    names[i].next = &names[i - 1];
  }
  const mbedtls_x509_san_list* nameList = &names[nameCount - 1];

  // What the certificate may be used for: to prove who a TLS server is
  mbedtls_asn1_sequence& serverUse = work->serverUse;
  memset(&serverUse, 0, sizeof(serverUse));
  serverUse.buf.tag = MBEDTLS_ASN1_OID;
  serverUse.buf.p = (unsigned char*)MBEDTLS_OID_SERVER_AUTH;
  serverUse.buf.len = MBEDTLS_OID_SIZE(MBEDTLS_OID_SERVER_AUTH);

  mbedtls_pk_context& key = work->key;
  mbedtls_x509write_cert& writer = work->writer;
  mbedtls_pk_init(&key);
  mbedtls_x509write_crt_init(&writer);
  ready = ready && makeKey(&key);
  if (ready) {
    mbedtls_x509write_crt_set_version(&writer, MBEDTLS_X509_CRT_VERSION_3);
    mbedtls_x509write_crt_set_md_alg(&writer, MBEDTLS_MD_SHA256);
    // Signed with its own key: subject and issuer are the same
    mbedtls_x509write_crt_set_subject_key(&writer, &key);
    mbedtls_x509write_crt_set_issuer_key(&writer, &key);
    ready = mbedtls_x509write_crt_set_subject_name(&writer, subject) == 0 &&
            mbedtls_x509write_crt_set_issuer_name(&writer, subject) == 0 &&
            mbedtls_x509write_crt_set_serial_raw(&writer, serial, sizeof(serial)) == 0 &&
            mbedtls_x509write_crt_set_validity(&writer, notBefore, notAfter) == 0 &&
            // Not a certificate authority: it can't sign others
            mbedtls_x509write_crt_set_basic_constraints(&writer, 0, -1) == 0 &&
            mbedtls_x509write_crt_set_key_usage(&writer, MBEDTLS_X509_KU_DIGITAL_SIGNATURE) == 0 &&
            mbedtls_x509write_crt_set_ext_key_usage(&writer, &serverUse) == 0 &&
            mbedtls_x509write_crt_set_subject_alternative_name(&writer, nameList) == 0 &&
            mbedtls_x509write_crt_pem(&writer, (unsigned char*)certificatePem, certificateSize) == 0 &&
            mbedtls_pk_write_key_pem(&key, (unsigned char*)keyPem, keySize) == 0;
  }
  mbedtls_x509write_crt_free(&writer);
  mbedtls_pk_free(&key);
  if (!ready) {
    // Nothing of a key that wasn't handed out stays behind
    memset(keyPem, 0, keySize);
    certificatePem[0] = 0;
  }
  return ready;
}
