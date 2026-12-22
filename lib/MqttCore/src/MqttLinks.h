// The bridge can be connected to two brokers at once: one without encryption, one with (see src/Mqtt.h). Here:
// how long a connection that failed waits before its next try, and how a message that arrives over both
// connections is handled once only.
#ifndef MQTT_LINKS_H
#define MQTT_LINKS_H

#include <stddef.h>
#include <stdint.h>

namespace mqttcore {

// A connection try blocks the bridge for up to some seconds, so a connection that keeps failing is tried less
// and less often.
struct RetryTimes {
  uint32_t fastMs;      // between the first tries
  uint8_t fastTries;    // after this many failures in a row...
  uint32_t slowMs;      // ...this long between tries
  uint8_t slowTries;    // and after this many failures in a row...
  uint32_t slowestMs;   // ...this long
};

// Time to wait before the next try, after this many failures in a row.
uint32_t retryDelayMs(const RetryTimes& times, unsigned failures);

// Finds the messages that arrive twice because both connections lead to the same broker (or to brokers that
// pass messages on to each other). A command must not run twice: a bypass command, for example, would switch
// the bypass on and off again.
//
// Commands carry the alarm code, so the filter never keeps a message, only a 64-bit hash of it. A hash of a
// message with a short code in it is no secret, though: whoever can read it, and the key below, finds the code
// by trying all of them. So
//   - the hash is keyed with a number that the bridge makes at random at every start (setKey), which makes it
//     meaningless anywhere else;
//   - an entry is wiped as soon as its copy has arrived or its time is over (forgetOld);
//   - the caller doesn't use the filter at all while only one connection is on (see src/Mqtt.cpp).
class DuplicateFilter {
 public:
  // windowMs: how long after a message its copy on another connection counts as the same message.
  explicit DuplicateFilter(uint32_t windowMs);

  // The key of the hashes. Set it once, before the first message.
  void setKey(uint64_t key);

  // Call for every message. True when the same message (topic and payload) arrived over another connection less
  // than windowMs ago: drop this one. A message that comes twice over the same connection was sent twice, and
  // is no duplicate.
  bool seenOnOtherLink(uint8_t link, const char* topic, const uint8_t* payload, size_t length, uint32_t nowMs);

  // Wipe the entries whose time is over. Call often: without it they stay until the next message.
  void forgetOld(uint32_t nowMs);

  // True when nothing is kept (for tests).
  bool empty() const;

 private:
  struct Entry {
    uint64_t hash;
    uint32_t at;
    uint8_t link;
    bool used;
  };
  static const size_t kEntries = 8;

  uint64_t hashMessage(const char* topic, const uint8_t* payload, size_t length) const;
  static void forget(Entry& entry);

  uint32_t windowMs_;
  uint64_t key_;
  Entry entries_[kEntries];
};

}  // namespace mqttcore

#endif
