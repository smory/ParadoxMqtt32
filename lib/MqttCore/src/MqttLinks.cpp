#include "MqttLinks.h"

#include <string.h>

namespace mqttcore {

uint32_t retryDelayMs(const RetryTimes& times, unsigned failures) {
  if (failures < times.fastTries) {
    return times.fastMs;
  }
  if (failures < times.slowTries) {
    return times.slowMs;
  }
  return times.slowestMs;
}

// FNV-1a, 64 bits
static uint64_t hashBytes(uint64_t hash, const uint8_t* data, size_t size) {
  for (size_t i = 0; i < size; i++) {
    hash = (hash ^ data[i]) * 1099511628211ull;
  }
  return hash;
}

uint64_t DuplicateFilter::hashMessage(const char* topic, const uint8_t* payload, size_t length) const {
  // The key goes in at the start and again at the end
  uint64_t hash = 14695981039346656037ull ^ key_;
  // The topic with its terminating zero, so "a" + "bc" and "ab" + "c" differ
  hash = hashBytes(hash, reinterpret_cast<const uint8_t*>(topic), strlen(topic) + 1);
  hash = hashBytes(hash, payload, length);
  return hashBytes(hash, reinterpret_cast<const uint8_t*>(&key_), sizeof(key_));
}

// Through a volatile pointer, so the compiler can't drop it as a write that is never read.
void DuplicateFilter::forget(Entry& entry) {
  volatile uint8_t* bytes = reinterpret_cast<volatile uint8_t*>(&entry);
  for (size_t i = 0; i < sizeof(Entry); i++) {
    bytes[i] = 0;
  }
}

DuplicateFilter::DuplicateFilter(uint32_t windowMs) : windowMs_(windowMs), key_(0) {
  memset(entries_, 0, sizeof(entries_));
}

void DuplicateFilter::setKey(uint64_t key) {
  key_ = key;
}

void DuplicateFilter::forgetOld(uint32_t nowMs) {
  for (Entry& entry : entries_) {
    // Unsigned, so it stays right when the millisecond clock starts again from 0
    if (entry.used && nowMs - entry.at >= windowMs_) {
      forget(entry);
    }
  }
}

bool DuplicateFilter::empty() const {
  for (const Entry& entry : entries_) {
    if (entry.used || entry.hash != 0) {
      return false;
    }
  }
  return true;
}

bool DuplicateFilter::seenOnOtherLink(uint8_t link, const char* topic, const uint8_t* payload, size_t length,
                                      uint32_t nowMs) {
  forgetOld(nowMs);
  uint64_t hash = hashMessage(topic, payload, length);
  Entry* unused = NULL;
  Entry* oldest = &entries_[0];
  for (Entry& entry : entries_) {
    if (!entry.used) {
      unused = &entry;
      continue;
    }
    if (entry.hash == hash && entry.link != link) {
      // Each message pairs with one copy only: three sent over one broker are three, not two
      forget(entry);
      return true;
    }
    if (nowMs - entry.at > nowMs - oldest->at) {
      oldest = &entry;
    }
  }
  Entry* slot = unused != NULL ? unused : oldest;
  slot->hash = hash;
  slot->at = nowMs;
  slot->link = link;
  slot->used = true;
  return false;
}

}  // namespace mqttcore
