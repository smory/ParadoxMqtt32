#include "CertificateDates.h"

#include <stdint.h>
#include <stdio.h>

namespace mqttcore {

int compareMoments(const Moment& a, const Moment& b) {
  const int left[] = {a.year, a.month, a.day, a.hour, a.minute, a.second};
  const int right[] = {b.year, b.month, b.day, b.hour, b.minute, b.second};
  for (size_t i = 0; i < sizeof(left) / sizeof(left[0]); i++) {
    if (left[i] != right[i]) {
      return left[i] < right[i] ? -1 : 1;
    }
  }
  return 0;
}

static bool validAt(const ValidityPeriod& period, const Moment& now) {
  return compareMoments(now, period.from) >= 0 && compareMoments(now, period.to) <= 0;
}

Moment latestEnd(const ValidityPeriod* periods, size_t count) {
  Moment latest = {0, 0, 0, 0, 0, 0};
  for (size_t i = 0; i < count; i++) {
    if (i == 0 || compareMoments(periods[i].to, latest) > 0) {
      latest = periods[i].to;
    }
  }
  return latest;
}

Validity validityAt(const ValidityPeriod* periods, size_t count, const Moment& now, Moment* date) {
  bool anyValid = false;
  bool anyToCome = false;
  Moment validUntil = now;
  Moment nextStart = now;
  for (size_t i = 0; i < count; i++) {
    const ValidityPeriod& period = periods[i];
    if (validAt(period, now)) {
      if (!anyValid || compareMoments(period.to, validUntil) > 0) {
        validUntil = period.to;
      }
      anyValid = true;
    } else if (compareMoments(period.from, now) > 0) {
      if (!anyToCome || compareMoments(period.from, nextStart) < 0) {
        nextStart = period.from;
      }
      anyToCome = true;
    }
  }
  if (anyValid) {
    *date = validUntil;
    return Validity::Valid;
  }
  if (anyToCome) {
    *date = nextStart;
    return Validity::NotYetValid;
  }
  *date = latestEnd(periods, count);
  return Validity::Expired;
}

// Days since 1970-01-01 (Howard Hinnant's days_from_civil).
static int64_t dayNumber(const Moment& moment) {
  int64_t year = moment.year - (moment.month <= 2 ? 1 : 0);
  int64_t era = (year >= 0 ? year : year - 399) / 400;
  int64_t yearOfEra = year - era * 400;
  int64_t dayOfYear = (153 * (moment.month + (moment.month > 2 ? -3 : 9)) + 2) / 5 + moment.day - 1;
  int64_t dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
  return era * 146097 + dayOfEra - 719468;
}

static int64_t secondNumber(const Moment& moment) {
  return dayNumber(moment) * 86400 + moment.hour * 3600 + moment.minute * 60 + moment.second;
}

long daysUntil(const Moment& date, const Moment& now) {
  int64_t seconds = secondNumber(date) - secondNumber(now);
  if (seconds <= 0) {
    return 0;
  }
  return static_cast<long>(seconds / 86400);
}

void formatDate(const Moment& moment, char* out, size_t outSize) {
  snprintf(out, outSize, "%04d-%02d-%02d", moment.year, moment.month, moment.day);
}

void formatTimeLeft(long days, char* out, size_t outSize) {
  if (days <= 0) {
    snprintf(out, outSize, "less than a day left");
  } else if (days == 1) {
    snprintf(out, outSize, "1 day left");
  } else {
    snprintf(out, outSize, "%ld days left", days);
  }
}

}  // namespace mqttcore
