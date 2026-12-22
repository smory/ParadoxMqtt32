// The certificate the portal shows browsers over HTTPS, and its private key.
//
// There are two kinds. One the bridge makes itself: a new key and a certificate signed with that key, for the
// names and addresses the bridge has at that moment. A browser warns about it until it is told to trust it.
// Or the user's own: a certificate and its key from somewhere else, for example signed by a certificate
// authority of their own that their devices trust.
//
// Both are kept in /portalcert.json. The certificate is no secret: every browser gets it. The key is: it is
// sealed with the board's key (see DeviceCrypto.h), so the file alone, or the file on another board, gives
// nobody the means to pose as the bridge. The portal never shows the key again.
//
// As with the settings (see BridgeSettings.h), saving changes only the file. The bridge goes on with the
// certificate it started with until it restarts.
#ifndef PORTAL_CERTIFICATE_H
#define PORTAL_CERTIFICATE_H

#include <Arduino.h>

#include "TlsIdentity.h"

struct PortalCertificateStatus {
  bool saved;           // a certificate is saved
  bool usable;          // ...and HTTPS can run with it: this board read it and its key, and they belong together
  bool madeByBridge;    // the bridge made it itself; false: it is the user's own
  const char* problem;  // why it isn't usable; NULL when it is, or when none is saved
  bool described;       // facts are known: the certificate itself could be read
  CertificateFacts facts;
};

// Read the saved certificate and key. Call once at start, after loadSettings() (which mounts the file system)
// and deviceCryptoBegin().
void loadPortalCertificate();

// The certificate the bridge started with.
const PortalCertificateStatus& portalCertificate();
// ...for the HTTPS server; NULL unless it is usable.
TlsIdentity* portalIdentity();
// ...as PEM text, read from the file; "" when none is saved.
String portalCertificatePem();

// Is the bridge's certificate valid now? when gets the date there is to tell (see mqttcore::validityAt()).
// False when that can't be said: none is saved, it can't be read, or the clock isn't set yet.
bool portalCertificateValidity(mqttcore::Validity* validity, mqttcore::Moment* when);

// Check an own certificate with its key before it is saved: the crypto library reads both, the key is of a
// kind the bridge takes and belongs to the certificate, and the certificate is valid now (as far as the clock
// is set). Both as tidied PEM text (see portal::tidyPem() and portal::keepPrivateKeyBlock()). False: message
// says what is wrong.
bool checkOwnCertificate(const char* certificatePem, const char* keyPem, char* message, size_t messageSize);
// Save one that passed the check. False when it couldn't be sealed or written: the file is then as it was.
bool saveOwnCertificate(const char* certificatePem, const char* keyPem);

// Why the bridge can't make a certificate right now (a sentence), NULL when it can. It needs the date: the
// network time arrives shortly after the start.
const char* cantMakeCertificate();
// Make a certificate for the bridge's names and its address at this moment, valid for PortalCertificateDays,
// and save it. Takes about a second. False when it couldn't be made or saved: the file is then as it was.
bool makeAndSaveCertificate();

#endif
