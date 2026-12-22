// How browsers reach the portal: over HTTP (unencrypted), over HTTPS (encrypted), or both.
//
// The settings can switch either one off, but never both: the portal is the only way to change them back. Three
// things keep "HTTPS only" from locking the portal out:
// - HTTP can only be switched off by a form that itself came over HTTPS and leaves the certificate as it is: so
//   HTTPS has worked, on this board, in that browser and with that certificate, before it becomes the only way
//   in (see checkAccess). A new certificate comes into use with HTTP on.
// - While the bridge runs, the portal answers over HTTP whatever the settings say when it otherwise couldn't be
//   reached at all (see resolveAccess).
// - On the setup access point the portal answers over HTTP, and only over HTTP. There the switches can be set
//   back when HTTPS has stopped working for a reason the bridge can't see.
#ifndef PORTAL_ACCESS_H
#define PORTAL_ACCESS_H

#include <stddef.h>

namespace portal {

// Why the portal answers over HTTP although the settings switch HTTP off.
enum class AccessFallback {
  None,              // it doesn't: the portal is reachable as the settings say
  NothingOn,         // the settings switch both off (the portal never saves that: a damaged or hand-made file)
  HttpsNotReady,     // HTTPS is the only way in, but it can't run (see the certificate's state)
  SetupAccessPoint,  // the bridge is its own access point: there the portal is always on HTTP, and only there
};

struct Access {
  bool http;   // the portal answers on the HTTP port. False: that port only sends browsers on to HTTPS.
  bool https;  // the portal answers on the HTTPS port
  AccessFallback fallback;
};

// What the bridge does with the settings.
//   httpOn, httpsOn  the two switches
//   httpsReady       HTTPS can run: there is a certificate with its key that this board can use
//   setupMode        the bridge is its own setup access point: HTTP only. Phones open the setup page by
//                    themselves only over HTTP, and every name leads to the bridge there, so an HTTPS port
//                    would get the handshakes of everything a phone tries to reach.
// The result has http or https set, never neither.
Access resolveAccess(bool httpOn, bool httpsOn, bool httpsReady, bool setupMode);

// A sentence for the Status page about a fallback; NULL for None.
const char* accessFallbackText(AccessFallback fallback);

enum class AccessProblem {
  None,
  NothingOn,              // both switched off
  HttpsNeedsCertificate,  // HTTPS switched on without a certificate to show
  HttpOffNeedsHttps,      // HTTP switched off (or left off) by a form that came over HTTP
  NewCertificateNeedsHttp,  // ...or by one that changes the certificate: no browser has got through with the
                            // new one yet
};

// What a form asks for, and how it came.
struct AccessForm {
  bool httpOn;                // the two switches as the form has them
  bool httpsOn;
  bool certificateAfterSave;  // with this save, the bridge has a certificate and key it can use: one that is
                              // saved and stays, or one the form brings or asks for
  bool overHttps;             // the form came over HTTPS
  bool newCertificate;        // the form brings or asks for a new certificate: the one HTTPS will show after
                              // this save is not the one the form came over
};

// Check the switches of a form before they are saved.
AccessProblem checkAccess(const AccessForm& form);

// A sentence for the user, NULL for None.
const char* accessProblemText(AccessProblem problem);

// The portal's address for a browser that came to it at `host`: "https://" (encrypted) or "http://", the host
// without its port, then path. For leading a browser from one of the portal's two ways in to the other: a
// request over HTTP while only HTTPS is on, and the page after a save that switched one of them off.
// host: the request's Host header when it names the bridge, else the bridge's address. False (and out empty)
// when host is empty or isn't a host name or address, or out is too small. A path that isn't a plain portal path
// becomes "/": nothing else gets into the address.
bool portalLocation(bool encrypted, const char* host, const char* path, char* out, size_t outSize);

}  // namespace portal

#endif
