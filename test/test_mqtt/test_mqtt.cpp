// Tests for lib/MqttCore. They run on the computer: pio test -e native
#include <CertificateDates.h>
#include <MqttLinks.h>
#include <MqttLogin.h>
#include <MqttProblem.h>
#include <string.h>
#include <unity.h>

void setUp() {}
void tearDown() {}

// ---- MqttLinks: retries

static void test_retry_delay_grows_with_failures() {
  const mqttcore::RetryTimes times = {5000, 3, 15000, 10, 60000};
  TEST_ASSERT_EQUAL(5000, mqttcore::retryDelayMs(times, 0));
  TEST_ASSERT_EQUAL(5000, mqttcore::retryDelayMs(times, 2));
  TEST_ASSERT_EQUAL(15000, mqttcore::retryDelayMs(times, 3));
  TEST_ASSERT_EQUAL(15000, mqttcore::retryDelayMs(times, 9));
  TEST_ASSERT_EQUAL(60000, mqttcore::retryDelayMs(times, 10));
  TEST_ASSERT_EQUAL(60000, mqttcore::retryDelayMs(times, 100000));
}

// ---- MqttLinks: messages that arrive twice

static const char kInTopic[] = "bridge/in";
static const uint8_t kArm[] = "{\"password\":\"1234\",\"Command\":\"arm\"}";
static const uint8_t kBypass[] = "{\"password\":\"1234\",\"Command\":\"bypass\"}";

static bool seen(mqttcore::DuplicateFilter& filter, uint8_t link, const uint8_t* payload, size_t size, uint32_t now) {
  return filter.seenOnOtherLink(link, kInTopic, payload, size, now);
}

static void test_copy_on_the_other_link_is_a_duplicate() {
  mqttcore::DuplicateFilter filter(10000);
  TEST_ASSERT_FALSE(seen(filter, 0, kArm, sizeof(kArm), 1000));
  TEST_ASSERT_TRUE(seen(filter, 1, kArm, sizeof(kArm), 1005));
  // The pair is used up: the next one is a new message, whichever link it comes over
  TEST_ASSERT_FALSE(seen(filter, 1, kArm, sizeof(kArm), 1010));
  TEST_ASSERT_TRUE(seen(filter, 0, kArm, sizeof(kArm), 1015));
}

static void test_same_link_twice_is_no_duplicate() {
  mqttcore::DuplicateFilter filter(10000);
  TEST_ASSERT_FALSE(seen(filter, 0, kBypass, sizeof(kBypass), 1000));
  TEST_ASSERT_FALSE(seen(filter, 0, kBypass, sizeof(kBypass), 1100));  // sent twice: runs twice, as before
  // Both have a copy on the other link, and no more than that
  TEST_ASSERT_TRUE(seen(filter, 1, kBypass, sizeof(kBypass), 1200));
  TEST_ASSERT_TRUE(seen(filter, 1, kBypass, sizeof(kBypass), 1300));
  TEST_ASSERT_FALSE(seen(filter, 1, kBypass, sizeof(kBypass), 1400));
}

static void test_other_message_or_topic_is_no_duplicate() {
  mqttcore::DuplicateFilter filter(10000);
  TEST_ASSERT_FALSE(seen(filter, 0, kArm, sizeof(kArm), 1000));
  TEST_ASSERT_FALSE(seen(filter, 1, kBypass, sizeof(kBypass), 1001));
  TEST_ASSERT_FALSE(filter.seenOnOtherLink(1, "bridge/other", kArm, sizeof(kArm), 1002));
  TEST_ASSERT_FALSE(seen(filter, 1, kArm, sizeof(kArm) - 2, 1003));  // a shorter payload
  // Topic and payload don't run into each other
  TEST_ASSERT_FALSE(filter.seenOnOtherLink(0, "ab", reinterpret_cast<const uint8_t*>("c"), 1, 1004));
  TEST_ASSERT_FALSE(filter.seenOnOtherLink(1, "a", reinterpret_cast<const uint8_t*>("bc"), 2, 1005));
}

static void test_duplicate_only_within_the_window() {
  mqttcore::DuplicateFilter filter(10000);
  TEST_ASSERT_FALSE(seen(filter, 0, kArm, sizeof(kArm), 1000));
  TEST_ASSERT_FALSE(seen(filter, 1, kArm, sizeof(kArm), 11000));  // 10 s later: sent again on purpose
  TEST_ASSERT_TRUE(seen(filter, 0, kArm, sizeof(kArm), 20999));   // ...and that one's copy
}

static void test_duplicates_survive_the_clock_wrap() {
  mqttcore::DuplicateFilter filter(10000);
  TEST_ASSERT_FALSE(seen(filter, 0, kArm, sizeof(kArm), UINT32_MAX - 100));
  TEST_ASSERT_TRUE(seen(filter, 1, kArm, sizeof(kArm), 50));  // millis() started again from 0 in between
}

static void test_filter_keeps_working_when_full() {
  mqttcore::DuplicateFilter filter(10000);
  uint8_t payload[2] = {0, 0};
  for (uint8_t i = 0; i < 20; i++) {
    payload[0] = i;
    TEST_ASSERT_FALSE(seen(filter, 0, payload, sizeof(payload), 1000 + i));
  }
  // The latest ones are still known, the oldest gave way
  payload[0] = 19;
  TEST_ASSERT_TRUE(seen(filter, 1, payload, sizeof(payload), 1100));
  payload[0] = 0;
  TEST_ASSERT_FALSE(seen(filter, 1, payload, sizeof(payload), 1101));
}

static void test_filter_wipes_what_it_no_longer_needs() {
  mqttcore::DuplicateFilter filter(10000);
  filter.setKey(0x0123456789abcdefull);
  TEST_ASSERT_TRUE(filter.empty());

  // Matched by its copy: gone at once
  TEST_ASSERT_FALSE(seen(filter, 0, kArm, sizeof(kArm), 1000));
  TEST_ASSERT_FALSE(filter.empty());
  TEST_ASSERT_TRUE(seen(filter, 1, kArm, sizeof(kArm), 1005));
  TEST_ASSERT_TRUE(filter.empty());

  // No copy came: gone when its time is over, without another message having to arrive
  TEST_ASSERT_FALSE(seen(filter, 0, kArm, sizeof(kArm), 2000));
  filter.forgetOld(11999);
  TEST_ASSERT_FALSE(filter.empty());
  filter.forgetOld(12000);
  TEST_ASSERT_TRUE(filter.empty());

  // ...also across the wrap of the millisecond clock
  TEST_ASSERT_FALSE(seen(filter, 0, kArm, sizeof(kArm), UINT32_MAX - 100));
  filter.forgetOld(9000);
  TEST_ASSERT_FALSE(filter.empty());
  filter.forgetOld(9900);
  TEST_ASSERT_TRUE(filter.empty());
}

static void test_filter_works_with_any_key() {
  // The key changes the hashes, not what counts as a duplicate
  const uint64_t keys[] = {0, 1, 0x0123456789abcdefull, UINT64_MAX};
  for (uint64_t key : keys) {
    mqttcore::DuplicateFilter filter(10000);
    filter.setKey(key);
    TEST_ASSERT_FALSE(seen(filter, 0, kArm, sizeof(kArm), 1000));
    TEST_ASSERT_FALSE(seen(filter, 1, kBypass, sizeof(kBypass), 1001));
    TEST_ASSERT_TRUE(seen(filter, 1, kArm, sizeof(kArm), 1002));
    TEST_ASSERT_TRUE(seen(filter, 0, kBypass, sizeof(kBypass), 1003));
    TEST_ASSERT_TRUE(filter.empty());
  }
}

// ---- MqttLogin

static mqttcore::LoginRoutes routes(const char* plainServer, const char* tlsServer, bool tlsUsesPlainLogin) {
  mqttcore::LoginRoutes r = {true, plainServer, "1883", tlsServer, "8883", "", "", tlsUsesPlainLogin};
  return r;
}

static void test_login_stays_when_nothing_changes() {
  mqttcore::LoginRoutes saved = routes("broker.example", "broker.example", false);
  TEST_ASSERT_TRUE(mqttcore::plainLoginStaysWithItsBrokers(saved, saved));
  TEST_ASSERT_TRUE(mqttcore::tlsLoginStaysWithItsBroker(saved, saved));
  saved.tlsUsesPlainLogin = true;
  TEST_ASSERT_TRUE(mqttcore::plainLoginStaysWithItsBrokers(saved, saved));
  TEST_ASSERT_TRUE(mqttcore::tlsLoginStaysWithItsBroker(saved, saved));
}

static void test_plain_login_doesnt_follow_a_changed_server_or_port() {
  mqttcore::LoginRoutes saved = routes("broker.example", "", false);
  mqttcore::LoginRoutes next = routes("evil.example", "", false);
  TEST_ASSERT_FALSE(mqttcore::plainLoginStaysWithItsBrokers(saved, next));

  next = saved;
  next.plainPort = "1884";
  TEST_ASSERT_FALSE(mqttcore::plainLoginStaysWithItsBrokers(saved, next));

  // Taking the server away sends the password nowhere; putting another one in later is refused then
  mqttcore::LoginRoutes none = routes("", "", false);
  TEST_ASSERT_TRUE(mqttcore::plainLoginStaysWithItsBrokers(saved, none));
  TEST_ASSERT_FALSE(mqttcore::plainLoginStaysWithItsBrokers(none, next));
}

static void test_plain_login_doesnt_go_to_the_encrypted_broker_unasked() {
  mqttcore::LoginRoutes saved = routes("broker.example", "", false);
  // Switching "same login" on sends it to a server it wasn't saved for
  mqttcore::LoginRoutes next = routes("broker.example", "other.example", true);
  TEST_ASSERT_FALSE(mqttcore::plainLoginStaysWithItsBrokers(saved, next));
  // Without "same login" the encrypted connection doesn't get it
  next.tlsUsesPlainLogin = false;
  TEST_ASSERT_TRUE(mqttcore::plainLoginStaysWithItsBrokers(saved, next));

  // Saved with "same login": fine as long as that broker stays what it was
  saved = routes("broker.example", "tls.example", true);
  next = saved;
  TEST_ASSERT_TRUE(mqttcore::plainLoginStaysWithItsBrokers(saved, next));
  next.tlsServer = "evil.example";
  TEST_ASSERT_FALSE(mqttcore::plainLoginStaysWithItsBrokers(saved, next));
  next = saved;
  next.tlsCertificate = "another certificate";
  TEST_ASSERT_FALSE(mqttcore::plainLoginStaysWithItsBrokers(saved, next));
}

static void test_encrypted_broker_never_stands_in_for_an_unencrypted_one() {
  // The same server and port, but now without encryption: the password would cross the network in plain text
  mqttcore::LoginRoutes saved = {true, "", "1883", "broker.example", "8883", "", "", true};
  mqttcore::LoginRoutes next = {true, "broker.example", "8883", "broker.example", "8883", "", "", true};
  TEST_ASSERT_FALSE(mqttcore::plainLoginStaysWithItsBrokers(saved, next));
}

static void test_switching_the_plain_connection_on_needs_the_password_again() {
  // Encrypted only, with the unencrypted connection's login: that password has only ever gone through TLS
  mqttcore::LoginRoutes saved = {false, "broker.example", "1883", "broker.example", "8883", "", "", true};
  mqttcore::LoginRoutes next = saved;
  TEST_ASSERT_TRUE(mqttcore::plainLoginStaysWithItsBrokers(saved, next));  // saving again changes nothing
  next.plainOn = true;  // now it would cross the network in plain text
  TEST_ASSERT_FALSE(mqttcore::plainLoginStaysWithItsBrokers(saved, next));

  // Switching it off, and leaving it on, are fine
  saved.plainOn = true;
  next.plainOn = false;
  TEST_ASSERT_TRUE(mqttcore::plainLoginStaysWithItsBrokers(saved, next));
  next.plainOn = true;
  TEST_ASSERT_TRUE(mqttcore::plainLoginStaysWithItsBrokers(saved, next));

  // Off and with another server: refused although nothing is sent yet, so it can't be switched on later
  saved.plainOn = false;
  next = saved;
  next.plainServer = "evil.example";
  TEST_ASSERT_FALSE(mqttcore::plainLoginStaysWithItsBrokers(saved, next));

  // The encrypted connection's own password doesn't care
  next = saved;
  next.plainOn = true;
  next.tlsUsesPlainLogin = false;
  saved.tlsUsesPlainLogin = false;
  TEST_ASSERT_TRUE(mqttcore::tlsLoginStaysWithItsBroker(saved, next));
}

static void test_tls_login_stays_with_server_port_name_and_certificate() {
  mqttcore::LoginRoutes saved = {true, "", "1883", "broker.example", "8883", "broker", "CERT A", false};
  mqttcore::LoginRoutes next = saved;
  TEST_ASSERT_TRUE(mqttcore::tlsLoginStaysWithItsBroker(saved, next));

  next.tlsServer = "evil.example";
  TEST_ASSERT_FALSE(mqttcore::tlsLoginStaysWithItsBroker(saved, next));
  next = saved;
  next.tlsPort = "8884";
  TEST_ASSERT_FALSE(mqttcore::tlsLoginStaysWithItsBroker(saved, next));
  next = saved;
  next.tlsName = "evil";
  TEST_ASSERT_FALSE(mqttcore::tlsLoginStaysWithItsBroker(saved, next));
  next = saved;
  next.tlsCertificate = "CERT B";  // another certificate lets another server pass as the broker
  TEST_ASSERT_FALSE(mqttcore::tlsLoginStaysWithItsBroker(saved, next));
  next = saved;
  next.tlsCertificate = "";  // ...and so do the public authorities
  TEST_ASSERT_FALSE(mqttcore::tlsLoginStaysWithItsBroker(saved, next));

  // The unencrypted connection's settings don't matter to it
  next = saved;
  next.plainServer = "anything.example";
  TEST_ASSERT_TRUE(mqttcore::tlsLoginStaysWithItsBroker(saved, next));
}

static void test_tls_login_isnt_sent_while_the_plain_login_is_used() {
  mqttcore::LoginRoutes saved = {true, "", "1883", "broker.example", "8883", "", "", false};
  mqttcore::LoginRoutes next = {true, "", "1883", "evil.example", "8883", "", "", true};
  TEST_ASSERT_TRUE(mqttcore::tlsLoginStaysWithItsBroker(saved, next));  // not sent at all
  // ...but switching back to its own login afterwards doesn't send it to the changed server
  mqttcore::LoginRoutes back = {true, "", "1883", "evil.example", "8883", "", "", false};
  TEST_ASSERT_FALSE(mqttcore::tlsLoginStaysWithItsBroker(next, back));
  // No server, nowhere to send it
  mqttcore::LoginRoutes none = {true, "", "1883", "", "8883", "", "", false};
  TEST_ASSERT_TRUE(mqttcore::tlsLoginStaysWithItsBroker(saved, none));
  TEST_ASSERT_FALSE(mqttcore::tlsLoginStaysWithItsBroker(none, saved));
}

// ---- CertificateDates

static const mqttcore::ValidityPeriod kYear = {{2026, 3, 1, 12, 0, 0}, {2027, 3, 1, 12, 0, 0}};

static void test_compare_moments() {
  mqttcore::Moment a = {2026, 12, 20, 21, 30, 0};
  mqttcore::Moment b = a;
  TEST_ASSERT_EQUAL(0, mqttcore::compareMoments(a, b));
  b.second = 1;
  TEST_ASSERT_TRUE(mqttcore::compareMoments(a, b) < 0);
  TEST_ASSERT_TRUE(mqttcore::compareMoments(b, a) > 0);
  b = {2027, 1, 1, 0, 0, 0};  // a later year wins over smaller fields
  TEST_ASSERT_TRUE(mqttcore::compareMoments(a, b) < 0);
}

static mqttcore::Validity validity(const mqttcore::ValidityPeriod* periods, size_t count, mqttcore::Moment now,
                                   char* date) {
  mqttcore::Moment moment;
  mqttcore::Validity result = mqttcore::validityAt(periods, count, now, &moment);
  mqttcore::formatDate(moment, date, 11);
  return result;
}

static void test_validity_of_one_certificate() {
  using mqttcore::Validity;
  char date[11];
  TEST_ASSERT_TRUE(Validity::NotYetValid == validity(&kYear, 1, {2026, 3, 1, 11, 59, 59}, date));
  TEST_ASSERT_EQUAL_STRING("2026-03-01", date);  // from when
  TEST_ASSERT_TRUE(Validity::Valid == validity(&kYear, 1, {2026, 3, 1, 12, 0, 0}, date));
  TEST_ASSERT_EQUAL_STRING("2027-03-01", date);  // until when
  TEST_ASSERT_TRUE(Validity::Valid == validity(&kYear, 1, {2026, 12, 20, 0, 0, 0}, date));
  TEST_ASSERT_TRUE(Validity::Valid == validity(&kYear, 1, {2027, 3, 1, 12, 0, 0}, date));
  TEST_ASSERT_TRUE(Validity::Expired == validity(&kYear, 1, {2027, 3, 1, 12, 0, 1}, date));
  TEST_ASSERT_EQUAL_STRING("2027-03-01", date);  // since when

  TEST_ASSERT_TRUE(Validity::Expired == validity(NULL, 0, {2026, 12, 20, 0, 0, 0}, date));  // none at all
}

static void test_several_certificates_are_valid_while_one_is() {
  using mqttcore::Validity;
  char date[11];
  // The old certificate and its successor, pasted together for the time the broker changes over
  const mqttcore::ValidityPeriod rollover[] = {
      {{2025, 1, 1, 0, 0, 0}, {2027, 1, 1, 0, 0, 0}},
      {{2026, 12, 1, 0, 0, 0}, {2028, 12, 1, 0, 0, 0}},
  };
  TEST_ASSERT_TRUE(Validity::Valid == validity(rollover, 2, {2026, 6, 1, 0, 0, 0}, date));
  TEST_ASSERT_EQUAL_STRING("2027-01-01", date);  // only the old one is valid yet
  TEST_ASSERT_TRUE(Validity::Valid == validity(rollover, 2, {2026, 12, 20, 0, 0, 0}, date));
  TEST_ASSERT_EQUAL_STRING("2028-12-01", date);  // both: the one that lasts longer counts
  TEST_ASSERT_TRUE(Validity::Valid == validity(rollover, 2, {2027, 6, 1, 0, 0, 0}, date));  // the old one ran out
  TEST_ASSERT_EQUAL_STRING("2028-12-01", date);
  TEST_ASSERT_TRUE(Validity::Expired == validity(rollover, 2, {2029, 1, 1, 0, 0, 0}, date));
  TEST_ASSERT_EQUAL_STRING("2028-12-01", date);

  // A gap between them: nothing is valid in it, and the next one says from when
  const mqttcore::ValidityPeriod gap[] = {
      {{2027, 6, 1, 0, 0, 0}, {2028, 6, 1, 0, 0, 0}},
      {{2025, 1, 1, 0, 0, 0}, {2026, 1, 1, 0, 0, 0}},
      {{2027, 3, 1, 0, 0, 0}, {2027, 9, 1, 0, 0, 0}},
  };
  TEST_ASSERT_TRUE(Validity::NotYetValid == validity(gap, 3, {2026, 12, 20, 0, 0, 0}, date));
  TEST_ASSERT_EQUAL_STRING("2027-03-01", date);

  mqttcore::formatDate(mqttcore::latestEnd(gap, 3), date, sizeof(date));
  TEST_ASSERT_EQUAL_STRING("2028-06-01", date);
}

static void test_days_until() {
  TEST_ASSERT_EQUAL(365, mqttcore::daysUntil(kYear.to, {2026, 3, 1, 12, 0, 0}));
  TEST_ASSERT_EQUAL(30, mqttcore::daysUntil(kYear.to, {2027, 1, 30, 12, 0, 0}));
  TEST_ASSERT_EQUAL(29, mqttcore::daysUntil(kYear.to, {2027, 1, 30, 12, 0, 1}));  // rounded down
  TEST_ASSERT_EQUAL(0, mqttcore::daysUntil(kYear.to, {2027, 3, 1, 0, 0, 0}));     // the last 12 hours
  TEST_ASSERT_EQUAL(0, mqttcore::daysUntil(kYear.to, {2030, 1, 1, 0, 0, 0}));     // long over
  // Across a leap day
  TEST_ASSERT_EQUAL(2, mqttcore::daysUntil({2028, 3, 1, 0, 0, 0}, {2028, 2, 28, 0, 0, 0}));
  TEST_ASSERT_EQUAL(1, mqttcore::daysUntil({2027, 3, 1, 0, 0, 0}, {2027, 2, 28, 0, 0, 0}));
}

static void test_format_date() {
  char text[11];
  mqttcore::formatDate({2027, 3, 9, 23, 59, 59}, text, sizeof(text));
  TEST_ASSERT_EQUAL_STRING("2027-03-09", text);
}

static void test_format_time_left() {
  char text[24];
  mqttcore::formatTimeLeft(30, text, sizeof(text));
  TEST_ASSERT_EQUAL_STRING("30 days left", text);
  mqttcore::formatTimeLeft(2, text, sizeof(text));
  TEST_ASSERT_EQUAL_STRING("2 days left", text);
  mqttcore::formatTimeLeft(1, text, sizeof(text));
  TEST_ASSERT_EQUAL_STRING("1 day left", text);
  // The last 24 hours: daysUntil() rounds down to 0, while the end date shown may be tomorrow's
  mqttcore::formatTimeLeft(0, text, sizeof(text));
  TEST_ASSERT_EQUAL_STRING("less than a day left", text);
}

// ---- MqttProblem

static const char* problem(mqttcore::ConnectStep step, int code, bool ownCertificate = true) {
  static char text[160];
  memset(text, 0, sizeof(text));
  mqttcore::describeConnectProblem(step, code, ownCertificate, text, sizeof(text));
  return text;
}

static void test_problem_sentences() {
  using mqttcore::ConnectStep;
  TEST_ASSERT_NOT_NULL(strstr(problem(ConnectStep::FindServer, 0), "address wasn't found"));
  TEST_ASSERT_NOT_NULL(strstr(problem(ConnectStep::Open, 0), "didn't answer on this port"));

  TEST_ASSERT_NOT_NULL(strstr(problem(ConnectStep::Secure, mqttcore::kTlsCertificateRefused, true),
                              "the certificate in the settings"));
  TEST_ASSERT_NOT_NULL(strstr(problem(ConnectStep::Secure, mqttcore::kTlsCertificateRefused, false),
                              "public certificate authority"));
  TEST_ASSERT_NOT_NULL(strstr(problem(ConnectStep::Secure, mqttcore::kTlsCertificateRefused), "another server name"));
  TEST_ASSERT_NOT_NULL(strstr(problem(ConnectStep::Secure, mqttcore::kTlsConnectionEnded), "usually 8883"));
  TEST_ASSERT_NOT_NULL(strstr(problem(ConnectStep::Secure, mqttcore::kTlsFatalAlert), "client certificate"));
  TEST_ASSERT_NOT_NULL(strstr(problem(ConnectStep::Secure, mqttcore::kTlsNoCommonVersion), "TLS 1.2"));
  TEST_ASSERT_NOT_NULL(strstr(problem(ConnectStep::Secure, mqttcore::kTlsOutOfMemory), "memory"));
  TEST_ASSERT_NOT_NULL(strstr(problem(ConnectStep::Secure, mqttcore::kTlsNoAnswer), "not in time"));
  TEST_ASSERT_NOT_NULL(strstr(problem(ConnectStep::Secure, -0x7A00), "TLS error -0x7A00"));

  TEST_ASSERT_NOT_NULL(strstr(problem(ConnectStep::LogIn, mqttcore::kMqttBadCredentials), "user name or the password"));
  TEST_ASSERT_NOT_NULL(strstr(problem(ConnectStep::LogIn, mqttcore::kMqttUnauthorized), "doesn't let this user"));
  TEST_ASSERT_NOT_NULL(strstr(problem(ConnectStep::LogIn, mqttcore::kMqttNoAnswer), "in time"));
  TEST_ASSERT_NOT_NULL(strstr(problem(ConnectStep::LogIn, -3), "state -3"));
}

static void test_problem_sentences_fit_the_status_page() {
  using mqttcore::ConnectStep;
  // src/Mqtt.cpp keeps them in 160 bytes: none may be cut off
  const int tlsCodes[] = {mqttcore::kTlsCertificateRefused, mqttcore::kTlsFatalAlert, mqttcore::kTlsNoCommonVersion,
                          mqttcore::kTlsConnectionEnded, mqttcore::kTlsOutOfMemory, mqttcore::kTlsNoAnswer, -0x7FFF};
  for (int code : tlsCodes) {
    for (int own = 0; own < 2; own++) {
      TEST_ASSERT_TRUE(strlen(problem(ConnectStep::Secure, code, own == 1)) < 159);
    }
  }
  for (int code = -5; code <= 6; code++) {
    TEST_ASSERT_TRUE(strlen(problem(ConnectStep::LogIn, code)) < 159);
  }
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_retry_delay_grows_with_failures);
  RUN_TEST(test_copy_on_the_other_link_is_a_duplicate);
  RUN_TEST(test_same_link_twice_is_no_duplicate);
  RUN_TEST(test_other_message_or_topic_is_no_duplicate);
  RUN_TEST(test_duplicate_only_within_the_window);
  RUN_TEST(test_duplicates_survive_the_clock_wrap);
  RUN_TEST(test_filter_keeps_working_when_full);
  RUN_TEST(test_filter_wipes_what_it_no_longer_needs);
  RUN_TEST(test_filter_works_with_any_key);
  RUN_TEST(test_login_stays_when_nothing_changes);
  RUN_TEST(test_plain_login_doesnt_follow_a_changed_server_or_port);
  RUN_TEST(test_plain_login_doesnt_go_to_the_encrypted_broker_unasked);
  RUN_TEST(test_encrypted_broker_never_stands_in_for_an_unencrypted_one);
  RUN_TEST(test_switching_the_plain_connection_on_needs_the_password_again);
  RUN_TEST(test_tls_login_stays_with_server_port_name_and_certificate);
  RUN_TEST(test_tls_login_isnt_sent_while_the_plain_login_is_used);
  RUN_TEST(test_compare_moments);
  RUN_TEST(test_validity_of_one_certificate);
  RUN_TEST(test_several_certificates_are_valid_while_one_is);
  RUN_TEST(test_days_until);
  RUN_TEST(test_format_date);
  RUN_TEST(test_format_time_left);
  RUN_TEST(test_problem_sentences);
  RUN_TEST(test_problem_sentences_fit_the_status_page);
  return UNITY_END();
}
