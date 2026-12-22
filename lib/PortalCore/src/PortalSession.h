// The portal's lock. The portal is locked until the right password is entered, then unlocked for one browser for
// a limited time. Wrong passwords make the next try wait.
//
// Times are milliseconds since boot (millis()), which wrap after 49 days: only differences are used.
#ifndef PORTAL_SESSION_H
#define PORTAL_SESSION_H

#include <stddef.h>
#include <stdint.h>

namespace portal {

const size_t kTokenBytes = 16;                // 128 random bits
const size_t kTokenLength = 2 * kTokenBytes;  // as hex text

struct SessionLimits {
  uint32_t idleMs;       // the portal locks when no request came for this long
  uint32_t maxMs;        // ...and this long after unlocking at the latest
  uint8_t freeAttempts;  // wrong passwords before the waiting starts
  uint32_t firstWaitMs;  // wait after that; it doubles with every further wrong password
  uint32_t maxWaitMs;    // ...up to this
};

class Session {
 public:
  explicit Session(const SessionLimits& limits);

  // How long until a password may be tried, 0 when now. Check before comparing a password, so that guessing is
  // slow and a password check (which blocks the bridge for a moment) can't be requested in a loop.
  uint32_t loginWaitMs(uint32_t now);
  void loginFailed(uint32_t now);

  // Unlock for one browser. random: 2 * kTokenBytes fresh random bytes, for the session ID (the browser's cookie)
  // and the form token. Ends an earlier unlock and forgets the wrong passwords. encrypted: the browser unlocked
  // the portal over HTTPS.
  void unlock(const uint8_t* random, uint32_t now, bool encrypted = false);
  void lock();
  // False once a limit has passed (the session is then locked).
  bool unlocked(uint32_t now);

  // True when the portal is unlocked, id is its session ID, and the request comes the way the portal was unlocked
  // (encrypted: over HTTPS). Counts as activity: the idle time starts again.
  //
  // An unlock over HTTPS doesn't count over HTTP: browsers send that session's cookie over HTTPS only, so over
  // HTTP it comes from someone who got hold of it some other way, or from a browser that was talked into
  // sending it where it can be read. And the other way round, a session ID that has travelled unencrypted
  // doesn't open the portal's encrypted side.
  bool accepts(const char* id, uint32_t now, bool encrypted = false);
  // True when token is this session's form token. Every form carries it, so another web site can't post one
  // through the unlocked browser (cross-site request forgery).
  bool formTokenMatches(const char* token) const;

  const char* id() const { return id_; }
  const char* formToken() const { return formToken_; }
  // Time until the portal locks if no request comes; 0 when locked.
  uint32_t remainingMs(uint32_t now);

 private:
  SessionLimits limits_;
  bool unlocked_;
  bool encrypted_;  // unlocked over HTTPS
  uint32_t unlockedAt_;
  uint32_t lastRequestAt_;
  char id_[kTokenLength + 1];
  char formToken_[kTokenLength + 1];
  uint8_t failures_;
  uint32_t waitMs_;  // 0: no wait in progress
  uint32_t waitStartedAt_;
};

}  // namespace portal

#endif
