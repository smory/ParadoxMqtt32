// The certificates from the settings that the encrypted broker's certificate is checked against: can the crypto
// library read them, and when are they valid?
//
// The dates matter because the SDK's TLS library doesn't look at them (see lib/MqttCore/CertificateDates.h). For
// a self-signed certificate, the one in the settings is the broker's own, so its dates are the ones that count.
// The dates of a certificate that the broker shows and that is only signed by the one in the settings (or by a
// public authority) can't be checked: the TLS library doesn't keep that certificate.
#ifndef BROKER_CERTIFICATE_H
#define BROKER_CERTIFICATE_H

#include <CertificateDates.h>

// The most certificates the settings can hold
const size_t kMaxBrokerCertificates = 8;

// True when pem is one or more X.509 certificates that the crypto library can read. count gets how many there
// are, and periods (room for maxPeriods) the time each is valid, for as many as fit.
bool readCertificates(const char* pem, mqttcore::ValidityPeriod* periods, size_t maxPeriods, size_t* count);

// The time now (UTC). False while the clock isn't set: the network time hasn't arrived yet.
bool clockNow(mqttcore::Moment* now);

#endif
