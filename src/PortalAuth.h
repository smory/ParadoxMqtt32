// The portal's password and lock.
//
// The password is kept in /portal.json as a sealed hash (see lib/PortalCore/PortalPassword.h and DeviceCrypto.h),
// never as text. While none is set (a new board, or a board whose earlier firmware had no portal password), an
// empty password unlocks the portal, and the portal then lets nothing be done before one is set.
#ifndef PORTAL_AUTH_H
#define PORTAL_AUTH_H

#include <PortalHtml.h>
#include <PortalSession.h>

// Read the stored password. Call once at start, after loadSettings() (which mounts the file system) and
// deviceCryptoBegin().
void portalAuthBegin();

portal::PasswordState portalPasswordState();

// The lock: unlocked for one browser at a time.
portal::Session& portalSession();

enum class PasswordResult {
  Right,
  Wrong,
  Wait,         // too many wrong passwords: not checked (see portalSession().loginWaitMs())
  Unavailable,  // no password can be checked: the stored one is unreadable, or the crypto self-test failed
};

// Check a password. A wrong one counts towards the waiting time. While no password is set, only the empty
// password is right. Checking takes about a second (see PasswordHashMs in main.h), and the bridge does nothing
// else meanwhile.
PasswordResult checkPortalPassword(const char* password);

// Check a password and, when it is right, unlock the portal for the browser that sent it. encrypted: it came
// over HTTPS; the unlock then counts for HTTPS only (see portal::Session::accepts).
PasswordResult unlockPortal(const char* password, bool encrypted);

// Set or change the password (check it with portal::checkNewPassword() before). False when it couldn't be saved.
bool setPortalPassword(const char* password);

#endif
