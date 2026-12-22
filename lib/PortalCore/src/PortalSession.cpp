#include "PortalSession.h"

#include <string.h>

#include "PortalText.h"

namespace portal {

Session::Session(const SessionLimits& limits)
    : limits_(limits),
      unlocked_(false),
      encrypted_(false),
      unlockedAt_(0),
      lastRequestAt_(0),
      failures_(0),
      waitMs_(0),
      waitStartedAt_(0) {
  id_[0] = 0;
  formToken_[0] = 0;
}

uint32_t Session::loginWaitMs(uint32_t now) {
  if (waitMs_ == 0) {
    return 0;
  }
  uint32_t waited = now - waitStartedAt_;
  if (waited >= waitMs_) {
    // Over. Forget it, so it can't look unfinished again after millis() has wrapped.
    waitMs_ = 0;
    return 0;
  }
  return waitMs_ - waited;
}

void Session::loginFailed(uint32_t now) {
  if (failures_ < UINT8_MAX) {
    failures_++;
  }
  if (failures_ < limits_.freeAttempts) {
    return;
  }
  uint32_t wait = limits_.firstWaitMs;
  for (uint8_t i = limits_.freeAttempts; i < failures_ && wait < limits_.maxWaitMs; i++) {
    wait = wait > limits_.maxWaitMs / 2 ? limits_.maxWaitMs : wait * 2;
  }
  waitMs_ = wait < limits_.maxWaitMs ? wait : limits_.maxWaitMs;
  waitStartedAt_ = now;
}

void Session::unlock(const uint8_t* random, uint32_t now, bool encrypted) {
  toHex(random, kTokenBytes, id_);
  toHex(random + kTokenBytes, kTokenBytes, formToken_);
  unlocked_ = true;
  encrypted_ = encrypted;
  unlockedAt_ = now;
  lastRequestAt_ = now;
  failures_ = 0;
  waitMs_ = 0;
}

void Session::lock() {
  unlocked_ = false;
  wipe(id_, sizeof(id_));
  wipe(formToken_, sizeof(formToken_));
}

bool Session::unlocked(uint32_t now) {
  if (!unlocked_) {
    return false;
  }
  if (now - lastRequestAt_ >= limits_.idleMs || now - unlockedAt_ >= limits_.maxMs) {
    lock();
    return false;
  }
  return true;
}

// Compares all kTokenLength characters whatever text holds, so the time doesn't show how much matched.
static bool tokenMatches(const char* token, const char* text) {
  char padded[kTokenLength] = {0};
  size_t length = strlen(text);
  memcpy(padded, text, length < kTokenLength ? length : kTokenLength);
  return sameBytes(token, padded, kTokenLength) && length == kTokenLength;
}

bool Session::accepts(const char* id, uint32_t now, bool encrypted) {
  if (!unlocked(now) || encrypted != encrypted_ || id == NULL || !tokenMatches(id_, id)) {
    return false;
  }
  lastRequestAt_ = now;
  return true;
}

bool Session::formTokenMatches(const char* token) const {
  return unlocked_ && token != NULL && tokenMatches(formToken_, token);
}

uint32_t Session::remainingMs(uint32_t now) {
  if (!unlocked(now)) {
    return 0;
  }
  uint32_t idleLeft = limits_.idleMs - (now - lastRequestAt_);
  uint32_t maxLeft = limits_.maxMs - (now - unlockedAt_);
  return idleLeft < maxLeft ? idleLeft : maxLeft;
}

}  // namespace portal
