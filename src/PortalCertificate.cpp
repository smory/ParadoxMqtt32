#include "PortalCertificate.h"

#include <FS.h>
#include <SPIFFS.h>
#include <WiFi.h>
#include <memory>
#include <new>

#include <PortalForm.h>
#include <PortalPassword.h>
#include <PortalText.h>

#include "BrokerCertificate.h"
#include "DeviceCrypto.h"
#include "Log.h"
#include "main.h"

// {"origin":"bridge" or "own","certificate":"<PEM text>","key":"<the key's PEM text, sealed, as hex>"}
static const char* const kFile = "/portalcert.json";
// A save writes this file first and renames it, so a power cut during a save leaves the old certificate or the
// new one, never half a file
static const char* const kTempFile = "/portalcert.tmp";

static const char kOriginBridge[] = "bridge";
static const char kOriginOwn[] = "own";

// For deviceCrypto(): the key the private key is sealed with. Never rename: the files on the boards depend on it.
static const char kSealPurpose[] = "portal-tls-key";

// Room for what the bridge makes itself (see makeSelfSignedCertificate())
static const size_t kMadeCertificateSize = 1500;
static const size_t kMadeKeySize = 400;

static const char kProblemFile[] = "The saved certificate can't be read: its file is damaged.";
static const char kProblemSeal[] =
    "This board can't read the saved certificate's key: it was saved on another board, or the board's own key "
    "was erased.";

static PortalCertificateStatus status = {};
static TlsIdentity identity;

namespace {

// Memory that held a key is cleared before it is given back.
struct SecretBuffer {
  explicit SecretBuffer(size_t bytes) : size(bytes), data(new (std::nothrow) uint8_t[bytes]) {
    if (data != NULL)
    {
      memset(data, 0, size);
    }
  }
  ~SecretBuffer() {
    if (data != NULL)
    {
      portal::wipe(data, size);
      delete[] data;
    }
  }
  SecretBuffer(const SecretBuffer&) = delete;
  SecretBuffer& operator=(const SecretBuffer&) = delete;

  size_t size;
  uint8_t* data;
};

// What the file holds.
struct StoredCertificate {
  bool madeByBridge;
  String certificate;
  String sealedKey;
};

}  // namespace

// Read a certificate file. False when it isn't whole: it can't be opened or parsed, or something is missing.
// withKey false: the sealed key isn't taken into memory, only whether it is there.
static bool readFile(const char* path, StoredCertificate* stored, bool withKey = true){
  File file = SPIFFS.open(path, "r");
  if (!file)
  {
    return false;
  }
  JsonDocument json;
  DeserializationError error;
  if (withKey)
  {
    error = deserializeJson(json, file);
  }
  else
  {
    JsonDocument wanted;
    wanted["origin"] = true;
    wanted["certificate"] = true;
    error = deserializeJson(json, file, DeserializationOption::Filter(wanted));
  }
  file.close();
  if (!withKey && !error)
  {
    json["key"] = "-";  // left out on purpose
  }
  const char* origin = json["origin"];
  const char* certificate = json["certificate"];
  const char* key = json["key"];
  if (error || origin == NULL || certificate == NULL || key == NULL || certificate[0] == 0 || key[0] == 0)
  {
    return false;
  }
  stored->madeByBridge = strcmp(origin, kOriginBridge) == 0;
  stored->certificate = certificate;
  stored->sealedKey = key;
  return stored->certificate.length() > 0 && stored->sealedKey.length() > 0;
}

// The file as it is, or as an interrupted save left it. False when there is none.
static bool fileExists(){
  if (!SPIFFS.exists(kFile) && SPIFFS.exists(kTempFile))
  {
    // A save was interrupted. After the old file was removed, the temporary file is whole and holds the new
    // certificate. Before that it may be cut off: then that save never happened.
    StoredCertificate whole;
    if (readFile(kTempFile, &whole))
    {
      SPIFFS.rename(kTempFile, kFile);
    }
    else
    {
      trc(F("An unfinished portal certificate file is removed"));
      SPIFFS.remove(kTempFile);
    }
  }
  return SPIFFS.exists(kFile);
}

// The key's PEM text from its sealed form. False when this board can't open it.
static bool unsealKey(const String& sealedHex, SecretBuffer& key){
  size_t sealedSize = sealedHex.length() / 2;
  std::unique_ptr<uint8_t[]> sealed(new (std::nothrow) uint8_t[sealedSize + 1]);
  size_t keySize = 0;
  // One byte stays free for the text's terminating zero
  bool opened = sealed != NULL && key.data != NULL && deviceCryptoWorks() &&
                portal::fromHex(sealedHex.c_str(), sealed.get(), sealedSize, &sealedSize) &&
                deviceCrypto().unseal(kSealPurpose, sealed.get(), sealedSize, key.data, key.size - 1, &keySize) &&
                keySize > 0;
  if (opened)
  {
    key.data[keySize] = 0;
    opened = strlen((const char*)key.data) == keySize;  // text, all of it
  }
  return opened;
}

void loadPortalCertificate(){
  status = {};
  identity.clear();
  if (!fileExists())
  {
    return;
  }
  status.saved = true;
  StoredCertificate stored;
  if (!readFile(kFile, &stored))
  {
    trc(F("The portal certificate file can't be read"));
    status.problem = kProblemFile;
    return;
  }
  status.madeByBridge = stored.madeByBridge;
  status.described = describeCertificate(stored.certificate.c_str(), &status.facts);

  SecretBuffer key(stored.sealedKey.length() / 2 + 1);
  if (!unsealKey(stored.sealedKey, key))
  {
    trc(F("The portal certificate's key can't be read on this board"));
    status.problem = kProblemSeal;
    return;
  }
  IdentityProblem problem = identity.read(stored.certificate.c_str(), (const char*)key.data);
  if (problem != IdentityProblem::None)
  {
    trc(F("The portal certificate can't be used"));
    status.problem = identityProblemText(problem);
    return;
  }
  status.usable = true;
}

const PortalCertificateStatus& portalCertificate(){
  return status;
}

TlsIdentity* portalIdentity(){
  return status.usable && identity.ready() ? &identity : NULL;
}

String portalCertificatePem(){
  StoredCertificate stored;
  if (!status.saved || !readFile(kFile, &stored, false))
  {
    return String();
  }
  return stored.certificate;
}

bool portalCertificateValidity(mqttcore::Validity* validity, mqttcore::Moment* when){
  mqttcore::Moment now;
  if (!status.described || !clockNow(&now))
  {
    return false;
  }
  *validity = mqttcore::validityAt(&status.facts.validity, 1, now, when);
  return true;
}

// Seal the key and write the file. The certificate in use stays as it is (see the header).
static bool save(bool madeByBridge, const char* certificatePem, const char* keyPem){
  size_t keySize = strlen(keyPem);
  size_t sealedSize = keySize + portal::kSealOverhead;
  std::unique_ptr<uint8_t[]> sealed(new (std::nothrow) uint8_t[sealedSize]);
  std::unique_ptr<char[]> hex(new (std::nothrow) char[2 * sealedSize + 1]);
  if (sealed == NULL || hex == NULL || keySize == 0 || !deviceCryptoWorks() ||
      !deviceCrypto().seal(kSealPurpose, (const uint8_t*)keyPem, keySize, sealed.get(), sealedSize, &sealedSize))
  {
    // Never as plain text instead
    trc(F("The portal certificate's key couldn't be sealed: not saved"));
    return false;
  }
  portal::toHex(sealed.get(), sealedSize, hex.get());

  JsonDocument json;
  json["origin"] = madeByBridge ? kOriginBridge : kOriginOwn;
  json["certificate"] = certificatePem;
  json["key"] = (const char*)hex.get();
  File file = SPIFFS.open(kTempFile, "w");
  if (!file)
  {
    trc(F("Can't write the portal certificate file"));
    return false;
  }
  size_t written = serializeJson(json, file);
  file.close();
  if (json.overflowed() || written == 0 || written != measureJson(json))
  {
    trc(F("Can't write the portal certificate file"));
    SPIFFS.remove(kTempFile);
    return false;
  }
  // From here on the new certificate is the saved one: should the rename fail, the next start picks up the
  // temporary file.
  SPIFFS.remove(kFile);
  if (!SPIFFS.rename(kTempFile, kFile))
  {
    trc(F("Can't rename the portal certificate file"));
  }
  return true;
}

bool checkOwnCertificate(const char* certificatePem, const char* keyPem, char* message, size_t messageSize){
  // Not on the stack (about two kilobytes): this runs deep inside a request to the portal
  std::unique_ptr<TlsIdentity> own(new (std::nothrow) TlsIdentity);
  if (own == NULL)
  {
    strlcpy(message, "The bridge is out of memory. Try again.", messageSize);
    return false;
  }
  IdentityProblem problem = own->read(certificatePem, keyPem);
  own.reset();
  if (problem != IdentityProblem::None)
  {
    strlcpy(message, identityProblemText(problem), messageSize);
    return false;
  }
  // The dates of the bridge's own certificate, the first one. Without a clock they aren't checked: browsers do.
  CertificateFacts facts;
  mqttcore::Moment now;
  if (!describeCertificate(certificatePem, &facts) || !clockNow(&now))
  {
    return true;
  }
  mqttcore::Moment when;
  char date[11];
  mqttcore::Validity validity = mqttcore::validityAt(&facts.validity, 1, now, &when);
  mqttcore::formatDate(when, date, sizeof(date));
  switch (validity)
  {
    case mqttcore::Validity::Expired:
      snprintf(message, messageSize, "The certificate ran out on %s.", date);
      return false;
    case mqttcore::Validity::NotYetValid:
      snprintf(message, messageSize, "The certificate is valid only from %s.", date);
      return false;
    case mqttcore::Validity::Valid:
      break;
  }
  return true;
}

bool saveOwnCertificate(const char* certificatePem, const char* keyPem){
  return save(false, certificatePem, keyPem);
}

const char* cantMakeCertificate(){
  if (!deviceCryptoWorks())
  {
    return "The bridge can't make a certificate: the board's crypto self-test failed.";
  }
  if (time(NULL) < ClockSetAfter)
  {
    return "The bridge can't make a certificate right now: it doesn't know the date yet. It gets the time from "
           "the internet shortly after it starts.";
  }
  return NULL;
}

bool makeAndSaveCertificate(){
  if (cantMakeCertificate() != NULL)
  {
    return false;
  }
  // The names and addresses the bridge is reached by: its host name, the same on the local network (mDNS), its
  // address right now, and the one it has as the setup access point
  static const char* const kNames[] = {Hostname, Hostname ".local"};
  static const uint8_t kAccessPointAddress[4] = {192, 168, 4, 1};
  uint8_t addresses[2][4];
  size_t addressCount = 0;
  if (WiFi.status() == WL_CONNECTED)
  {
    IPAddress address = WiFi.localIP();
    for (size_t i = 0; i < 4; i++)
    {
      addresses[addressCount][i] = address[i];
    }
    addressCount++;
  }
  memcpy(addresses[addressCount++], kAccessPointAddress, sizeof(kAccessPointAddress));
  CertificateRequest request = {
    Hostname, kNames, sizeof(kNames) / sizeof(kNames[0]), addresses, addressCount, time(NULL), PortalCertificateDays,
  };

  SecretBuffer key(kMadeKeySize);
  std::unique_ptr<char[]> certificate(new (std::nothrow) char[kMadeCertificateSize]);
  if (key.data == NULL || certificate == NULL ||
      !makeSelfSignedCertificate(request, certificate.get(), kMadeCertificateSize, (char*)key.data, key.size))
  {
    trc(F("The portal certificate couldn't be made"));
    return false;
  }
  // As the portal keeps PEM text: without the line end after the last line
  portal::tidyPem(certificate.get());
  portal::tidyPem((char*)key.data);
  return save(true, certificate.get(), (const char*)key.data);
}
