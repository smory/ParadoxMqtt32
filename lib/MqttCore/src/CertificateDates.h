// The time certificates are valid for, compared with the clock.
//
// The SDK's TLS library is built without date checks (most boards have no clock when they start), so it accepts
// an expired certificate. The bridge has a clock once the network time has arrived, and checks the dates of the
// certificates in its settings itself (see src/BrokerCertificate.h).
//
// The settings can hold several certificates. Each of them can vouch for the broker on its own (a new
// certificate next to the old one, for the time the broker changes over), so together they count as valid as
// long as one of them is.
#ifndef CERTIFICATE_DATES_H
#define CERTIFICATE_DATES_H

#include <stddef.h>

namespace mqttcore {

// A point in time, UTC.
struct Moment {
  int year;
  int month;   // 1 to 12
  int day;     // 1 to 31
  int hour;
  int minute;
  int second;
};

// Negative, zero or positive: a is before, equal to or after b.
int compareMoments(const Moment& a, const Moment& b);

// The time during which a certificate is valid: from `from` up to and including `to`.
struct ValidityPeriod {
  Moment from;
  Moment to;
};

enum class Validity {
  Valid,        // at least one certificate is valid now
  NotYetValid,  // none is, but one will be
  Expired,      // all have run out (also the answer for no certificates at all)
};

// Are the certificates valid at `now`? date gets what there is to tell about it:
//   Valid        until when: the end of the one that lasts longest of those valid now
//   NotYetValid  from when: the start of the next one
//   Expired      since when: the end of the one that lasted longest
Validity validityAt(const ValidityPeriod* periods, size_t count, const Moment& now, Moment* date);

// The end of the certificate that lasts longest, whatever the time is now.
Moment latestEnd(const ValidityPeriod* periods, size_t count);

// Whole days from now until date, rounded down; 0 when date has passed.
long daysUntil(const Moment& date, const Moment& now);

// "2027-03-09". out needs 11 bytes.
void formatDate(const Moment& moment, char* out, size_t outSize);

// The time left, from daysUntil(): "12 days left", "1 day left", and "less than a day left" for 0 (next to
// tomorrow's date, "0 days left" would read as if it ended today). out needs 24 bytes.
void formatTimeLeft(long days, char* out, size_t outSize);

}  // namespace mqttcore

#endif
