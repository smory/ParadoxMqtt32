#include "PortalServers.h"

#include <WebServer.h>

#include <PortalForm.h>

#include "Log.h"
#include "Portal.h"
#include "PortalCertificate.h"
#include "SecureWebServer.h"
#include "WifiLink.h"
#include "main.h"

char portalHttpOn[2] = "1";
char portalHttpsOn[2] = "0";

static WebServer http(PortalHttpPort);
static SecureWebServer https(PortalHttpsPort);
// (Not named "access": the C library has a function of that name)
static portal::Access reached = {true, false, portal::AccessFallback::None};

void startPortalServers(){
  bool httpsRuns = false;
  // Not on the setup access point (see portal::resolveAccess())
  if (portalHttpsWanted() && !inSetupMode())
  {
    TlsIdentity* identity = portalIdentity();
    if (identity != NULL)
    {
      portalBegin(https, true);
      httpsRuns = https.beginSecure(identity->certificate(), identity->key());
    }
    if (!httpsRuns)
    {
      trc(F("HTTPS is switched on but can't start"));
    }
  }
  reached = portal::resolveAccess(portal::checkboxOn(portalHttpOn), portalHttpsWanted(), httpsRuns, inSetupMode());
  if (reached.http)
  {
    portalBegin(http, false);
  }
  else
  {
    portalSendOnToHttps(http);
  }
  http.begin();
}

void handlePortalServers(){
  http.handleClient();
  if (reached.https)
  {
    https.handleClient();
  }
}

const portal::Access& portalAccess(){
  return reached;
}

bool portalHttpsWanted(){
  return portal::checkboxOn(portalHttpsOn);
}
