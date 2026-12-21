#include "BrokerCertificate.h"

#include <mbedtls/x509_crt.h>
#include <string.h>
#include <time.h>

#include "main.h"

static mqttcore::Moment toMoment(const mbedtls_x509_time& time){
  mqttcore::Moment moment = {time.year, time.mon, time.day, time.hour, time.min, time.sec};
  return moment;
}

bool readCertificates(const char* pem, mqttcore::ValidityPeriod* periods, size_t maxPeriods, size_t* count){
  mbedtls_x509_crt chain;
  mbedtls_x509_crt_init(&chain);
  // The length counts the terminating zero: that is how the library knows it is PEM text. Anything but 0 means
  // that a certificate (or all of them) couldn't be read.
  bool readable = mbedtls_x509_crt_parse(&chain, (const unsigned char*)pem, strlen(pem) + 1) == 0;
  *count = 0;
  if (readable)
  {
    for (const mbedtls_x509_crt* certificate = &chain; certificate != NULL; certificate = certificate->next)
    {
      if (*count < maxPeriods)
      {
        periods[*count] = {toMoment(certificate->valid_from), toMoment(certificate->valid_to)};
      }
      (*count)++;
    }
  }
  mbedtls_x509_crt_free(&chain);
  return readable && *count > 0;
}

bool clockNow(mqttcore::Moment* now){
  time_t seconds = time(NULL);
  if (seconds < ClockSetAfter)
  {
    return false;
  }
  struct tm utc;
  gmtime_r(&seconds, &utc);
  *now = {utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday, utc.tm_hour, utc.tm_min, utc.tm_sec};
  return true;
}
