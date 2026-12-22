// Tests for lib/PortalCore. They run on the computer: pio test -e native
#include <PortalForm.h>
#include <PortalHtml.h>
#include <PortalHttp.h>
#include <PortalPassword.h>
#include <PortalSession.h>
#include <PortalText.h>
#include <SealedText.h>
#include <string.h>
#include <string>
#include <unity.h>

void setUp() {}
void tearDown() {}

// ---- PortalText

static void test_hex_round_trip() {
  const uint8_t bytes[] = {0x00, 0x1f, 0xa5, 0xff};
  char hex[9];
  portal::toHex(bytes, sizeof(bytes), hex);
  TEST_ASSERT_EQUAL_STRING("001fa5ff", hex);

  uint8_t back[4];
  size_t length = 0;
  TEST_ASSERT_TRUE(portal::fromHex("001FA5ff", back, sizeof(back), &length));
  TEST_ASSERT_EQUAL(4, length);
  TEST_ASSERT_EQUAL_MEMORY(bytes, back, 4);
}

static void test_hex_rejects_bad_text() {
  uint8_t out[2];
  size_t length = 0;
  TEST_ASSERT_FALSE(portal::fromHex("abc", out, sizeof(out), &length));     // odd length
  TEST_ASSERT_FALSE(portal::fromHex("zz", out, sizeof(out), &length));      // not hex
  TEST_ASSERT_FALSE(portal::fromHex("aabbcc", out, sizeof(out), &length));  // too long for out
}

static void test_same_bytes_and_wipe() {
  char a[] = "secret";
  TEST_ASSERT_TRUE(portal::sameBytes(a, "secret", 6));
  TEST_ASSERT_FALSE(portal::sameBytes(a, "secreT", 6));
  portal::wipe(a, sizeof(a));
  const char zeros[sizeof(a)] = {0};
  TEST_ASSERT_EQUAL_MEMORY(zeros, a, sizeof(a));
}

static void test_character_count() {
  TEST_ASSERT_EQUAL(0, portal::characterCount(""));
  TEST_ASSERT_EQUAL(5, portal::characterCount("heslo"));
  TEST_ASSERT_EQUAL(5, portal::characterCount("hes\xC5\x82o"));  // "hesło": 6 bytes, 5 characters
}

// ---- PortalSession

static const portal::SessionLimits kLimits = {
    300000,   // idle: 5 min
    1800000,  // at most 30 min
    5,        // wrong passwords before waiting
    30000,    // first wait: 30 s
    900000,   // longest wait: 15 min
};

static const uint8_t kRandom[2 * portal::kTokenBytes] = {
    0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10,
    0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xab, 0xac, 0xad, 0xae, 0xaf, 0xb0};
static const char kId[] = "0102030405060708090a0b0c0d0e0f10";
static const char kFormToken[] = "a1a2a3a4a5a6a7a8a9aaabacadaeafb0";

static void test_session_starts_locked() {
  portal::Session session(kLimits);
  TEST_ASSERT_FALSE(session.unlocked(0));
  TEST_ASSERT_FALSE(session.accepts("", 0));
  TEST_ASSERT_FALSE(session.accepts(kId, 0));
  TEST_ASSERT_FALSE(session.formTokenMatches(""));
  TEST_ASSERT_EQUAL(0, session.remainingMs(0));
}

static void test_session_unlock_and_lock() {
  portal::Session session(kLimits);
  session.unlock(kRandom, 1000);
  TEST_ASSERT_TRUE(session.unlocked(1000));
  TEST_ASSERT_EQUAL_STRING(kId, session.id());
  TEST_ASSERT_EQUAL_STRING(kFormToken, session.formToken());
  TEST_ASSERT_TRUE(session.accepts(kId, 2000));
  TEST_ASSERT_TRUE(session.formTokenMatches(kFormToken));

  TEST_ASSERT_FALSE(session.accepts("0102030405060708090a0b0c0d0e0f11", 2000));   // one digit off
  TEST_ASSERT_FALSE(session.accepts("0102030405060708090a0b0c0d0e0f", 2000));     // too short
  TEST_ASSERT_FALSE(session.accepts("0102030405060708090a0b0c0d0e0f1000", 2000)); // too long
  TEST_ASSERT_FALSE(session.accepts(NULL, 2000));
  TEST_ASSERT_FALSE(session.accepts(kFormToken, 2000));  // the form token isn't the session ID
  TEST_ASSERT_FALSE(session.formTokenMatches(kId));
  TEST_ASSERT_FALSE(session.formTokenMatches(NULL));

  session.lock();
  TEST_ASSERT_FALSE(session.unlocked(2000));
  TEST_ASSERT_FALSE(session.accepts(kId, 2000));
  TEST_ASSERT_FALSE(session.formTokenMatches(kFormToken));
  TEST_ASSERT_EQUAL_STRING("", session.id());
}

static void test_session_locks_when_idle() {
  portal::Session session(kLimits);
  session.unlock(kRandom, 0);
  TEST_ASSERT_EQUAL(300000, session.remainingMs(0));
  TEST_ASSERT_TRUE(session.accepts(kId, 299999));     // a request just in time starts the idle time again
  TEST_ASSERT_EQUAL(300000, session.remainingMs(299999));
  TEST_ASSERT_TRUE(session.unlocked(599998));
  TEST_ASSERT_FALSE(session.unlocked(599999));        // 5 minutes without a request
  TEST_ASSERT_FALSE(session.accepts(kId, 600000));    // and it stays locked
}

static void test_session_locks_after_longest_time() {
  portal::Session session(kLimits);
  session.unlock(kRandom, 0);
  for (uint32_t now = 60000; now < 1800000; now += 60000) {
    TEST_ASSERT_TRUE(session.accepts(kId, now));  // a request every minute
  }
  TEST_ASSERT_EQUAL(1, session.remainingMs(1799999));
  TEST_ASSERT_FALSE(session.accepts(kId, 1800000));
}

static void test_session_survives_millis_wrap() {
  portal::Session session(kLimits);
  uint32_t start = UINT32_MAX - 1000;
  session.unlock(kRandom, start);
  TEST_ASSERT_TRUE(session.accepts(kId, start + 2000));  // millis() wrapped in between
  TEST_ASSERT_FALSE(session.unlocked(start + 2000 + 300000));
}

static void test_new_unlock_replaces_the_old_one() {
  portal::Session session(kLimits);
  session.unlock(kRandom, 0);
  uint8_t other[2 * portal::kTokenBytes];
  memset(other, 0x77, sizeof(other));
  session.unlock(other, 1000);
  TEST_ASSERT_FALSE(session.accepts(kId, 1000));
  TEST_ASSERT_TRUE(session.accepts("77777777777777777777777777777777", 1000));
}

static void test_wrong_passwords_make_the_next_try_wait() {
  portal::Session session(kLimits);
  for (int i = 0; i < 4; i++) {
    session.loginFailed(1000);
    TEST_ASSERT_EQUAL(0, session.loginWaitMs(1000));  // the first wrong passwords cost nothing
  }
  session.loginFailed(1000);
  TEST_ASSERT_EQUAL(30000, session.loginWaitMs(1000));
  TEST_ASSERT_EQUAL(10000, session.loginWaitMs(21000));
  TEST_ASSERT_EQUAL(0, session.loginWaitMs(31000));

  session.loginFailed(31000);  // every further one doubles the wait
  TEST_ASSERT_EQUAL(60000, session.loginWaitMs(31000));
  session.loginFailed(91000);
  TEST_ASSERT_EQUAL(120000, session.loginWaitMs(91000));
}

static void test_wait_has_a_longest_time() {
  portal::Session session(kLimits);
  uint32_t now = 0;
  for (int i = 0; i < 300; i++) {  // more failures than the counter holds
    session.loginFailed(now);
    now += session.loginWaitMs(now);
  }
  session.loginFailed(now);
  TEST_ASSERT_EQUAL(900000, session.loginWaitMs(now));
}

static void test_unlock_forgets_wrong_passwords() {
  portal::Session session(kLimits);
  for (int i = 0; i < 5; i++) {
    session.loginFailed(0);
  }
  TEST_ASSERT_EQUAL(30000, session.loginWaitMs(0));
  session.unlock(kRandom, 30000);
  session.lock();
  TEST_ASSERT_EQUAL(0, session.loginWaitMs(30000));
  session.loginFailed(30000);
  TEST_ASSERT_EQUAL(0, session.loginWaitMs(30000));  // counting starts again
}

// ---- PortalPassword

// Stands in for the board's crypto. Not real cryptography: just enough to tell passwords, salts, purposes and
// boards apart, and to notice changed data.
class FakeCrypto : public portal::Crypto {
 public:
  uint8_t boardKey = 0x5A;
  uint8_t nextRandom = 1;
  uint32_t lastRounds = 0;
  bool failing = false;

  bool random(uint8_t* out, size_t size) override {
    for (size_t i = 0; i < size; i++) {
      out[i] = nextRandom++;
    }
    return !failing;
  }

  bool passwordHash(const char* password, const uint8_t* salt, size_t saltSize, uint32_t rounds, uint8_t* out,
                    size_t outSize) override {
    lastRounds = rounds;
    uint32_t state = 2166136261u ^ rounds;
    for (const char* at = password; *at != 0; at++) {
      state = (state ^ static_cast<uint8_t>(*at)) * 16777619u;
    }
    for (size_t i = 0; i < saltSize; i++) {
      state = (state ^ salt[i]) * 16777619u;
    }
    for (size_t i = 0; i < outSize; i++) {
      state = state * 1664525u + 1013904223u;
      out[i] = static_cast<uint8_t>(state >> 24);
    }
    return !failing;
  }

  bool seal(const char* purpose, const uint8_t* plain, size_t plainSize, uint8_t* out, size_t outSize,
            size_t* sealedSize) override {
    if (failing || outSize < plainSize + portal::kSealOverhead) {
      return false;
    }
    out[0] = 1;
    random(out + 1, 12);
    for (size_t i = 0; i < plainSize; i++) {
      out[13 + i] = plain[i] ^ boardKey ^ out[1 + i % 12];
    }
    memset(out + 13 + plainSize, tag(purpose, out, 13 + plainSize), 16);
    *sealedSize = plainSize + portal::kSealOverhead;
    return true;
  }

  bool unseal(const char* purpose, const uint8_t* sealed, size_t sealedSize, uint8_t* out, size_t outSize,
              size_t* plainSize) override {
    if (failing || sealedSize < portal::kSealOverhead || sealedSize - portal::kSealOverhead > outSize ||
        sealed[0] != 1) {
      return false;
    }
    size_t size = sealedSize - portal::kSealOverhead;
    uint8_t expected = tag(purpose, sealed, 13 + size);
    for (size_t i = 0; i < 16; i++) {
      if (sealed[13 + size + i] != expected) {
        return false;
      }
    }
    for (size_t i = 0; i < size; i++) {
      out[i] = sealed[13 + i] ^ boardKey ^ sealed[1 + i % 12];
    }
    *plainSize = size;
    return true;
  }

 private:
  uint8_t tag(const char* purpose, const uint8_t* data, size_t size) const {
    uint8_t sum = boardKey;
    for (const char* at = purpose; *at != 0; at++) {
      sum = static_cast<uint8_t>(sum * 31 + static_cast<uint8_t>(*at));
    }
    for (size_t i = 0; i < size; i++) {
      sum = static_cast<uint8_t>(sum * 31 + data[i]);
    }
    return sum;
  }
};

static void test_new_password_rules() {
  using portal::PasswordProblem;
  TEST_ASSERT_TRUE(PasswordProblem::None == portal::checkNewPassword("secret", "secret"));
  TEST_ASSERT_TRUE(PasswordProblem::TooShort == portal::checkNewPassword("", ""));
  TEST_ASSERT_TRUE(PasswordProblem::TooShort == portal::checkNewPassword("12345", "12345"));
  TEST_ASSERT_TRUE(PasswordProblem::Mismatch == portal::checkNewPassword("secret", "secreT"));
  // 5 characters in 10 bytes are still too short; 6 in 12 bytes are fine
  TEST_ASSERT_TRUE(PasswordProblem::TooShort ==
                   portal::checkNewPassword("\xC5\x82\xC5\x82\xC5\x82\xC5\x82\xC5\x82", "\xC5\x82\xC5\x82\xC5\x82\xC5\x82\xC5\x82"));
  TEST_ASSERT_TRUE(PasswordProblem::None == portal::checkNewPassword("\xC5\x82\xC5\x82\xC5\x82\xC5\x82\xC5\x82\xC5\x82",
                                                                     "\xC5\x82\xC5\x82\xC5\x82\xC5\x82\xC5\x82\xC5\x82"));
  std::string longest(64, 'x');
  std::string tooLong(65, 'x');
  TEST_ASSERT_TRUE(PasswordProblem::None == portal::checkNewPassword(longest.c_str(), longest.c_str()));
  TEST_ASSERT_TRUE(PasswordProblem::TooLong == portal::checkNewPassword(tooLong.c_str(), tooLong.c_str()));

  TEST_ASSERT_NULL(portal::passwordProblemText(PasswordProblem::None));
  TEST_ASSERT_NOT_NULL(portal::passwordProblemText(PasswordProblem::TooShort));
  TEST_ASSERT_NOT_NULL(portal::passwordProblemText(PasswordProblem::TooLong));
  TEST_ASSERT_NOT_NULL(portal::passwordProblemText(PasswordProblem::Mismatch));
}

static void test_stored_password_matches_only_the_password() {
  FakeCrypto crypto;
  char stored[portal::kStoredPasswordLength + 1];
  TEST_ASSERT_TRUE(portal::makeStoredPassword(crypto, "correct horse", 5000, stored, sizeof(stored)));
  TEST_ASSERT_EQUAL(portal::kStoredPasswordLength, strlen(stored));
  TEST_ASSERT_NULL(strstr(stored, "correct"));

  TEST_ASSERT_TRUE(portal::storedPasswordReadable(crypto, stored));
  TEST_ASSERT_TRUE(portal::PasswordCheck::Match == portal::checkPassword(crypto, stored, "correct horse"));
  TEST_ASSERT_EQUAL(5000, crypto.lastRounds);  // the rounds come from the record
  TEST_ASSERT_TRUE(portal::PasswordCheck::Wrong == portal::checkPassword(crypto, stored, "correct horsf"));
  TEST_ASSERT_TRUE(portal::PasswordCheck::Wrong == portal::checkPassword(crypto, stored, ""));
}

static void test_same_password_is_stored_differently_each_time() {
  FakeCrypto crypto;
  char first[portal::kStoredPasswordLength + 1];
  char second[portal::kStoredPasswordLength + 1];
  TEST_ASSERT_TRUE(portal::makeStoredPassword(crypto, "secret", 1000, first, sizeof(first)));
  TEST_ASSERT_TRUE(portal::makeStoredPassword(crypto, "secret", 1000, second, sizeof(second)));
  TEST_ASSERT_TRUE(strcmp(first, second) != 0);
  TEST_ASSERT_TRUE(portal::PasswordCheck::Match == portal::checkPassword(crypto, second, "secret"));
}

static void test_stored_password_is_unreadable_when_changed_or_from_another_board() {
  FakeCrypto crypto;
  char stored[portal::kStoredPasswordLength + 1];
  TEST_ASSERT_TRUE(portal::makeStoredPassword(crypto, "secret", 1000, stored, sizeof(stored)));

  char changed[sizeof(stored)];
  strcpy(changed, stored);
  changed[40] = changed[40] == '0' ? '1' : '0';
  TEST_ASSERT_TRUE(portal::PasswordCheck::Unreadable == portal::checkPassword(crypto, changed, "secret"));
  TEST_ASSERT_FALSE(portal::storedPasswordReadable(crypto, changed));

  char shortened[sizeof(stored)];
  strcpy(shortened, stored);
  shortened[portal::kStoredPasswordLength - 2] = 0;
  TEST_ASSERT_TRUE(portal::PasswordCheck::Unreadable == portal::checkPassword(crypto, shortened, "secret"));

  TEST_ASSERT_TRUE(portal::PasswordCheck::Unreadable == portal::checkPassword(crypto, "", "secret"));
  TEST_ASSERT_TRUE(portal::PasswordCheck::Unreadable == portal::checkPassword(crypto, "not hex", "secret"));
  TEST_ASSERT_TRUE(portal::PasswordCheck::Unreadable == portal::checkPassword(crypto, NULL, "secret"));

  FakeCrypto otherBoard;
  otherBoard.boardKey = 0x33;
  TEST_ASSERT_TRUE(portal::PasswordCheck::Unreadable == portal::checkPassword(otherBoard, stored, "secret"));
}

static void test_stored_password_needs_working_crypto_and_room() {
  FakeCrypto crypto;
  char stored[portal::kStoredPasswordLength + 1];
  char small[portal::kStoredPasswordLength];
  TEST_ASSERT_FALSE(portal::makeStoredPassword(crypto, "secret", 1000, small, sizeof(small)));
  TEST_ASSERT_FALSE(portal::makeStoredPassword(crypto, "secret", 0, stored, sizeof(stored)));
  crypto.failing = true;
  TEST_ASSERT_FALSE(portal::makeStoredPassword(crypto, "secret", 1000, stored, sizeof(stored)));
}

// ---- PortalHttp

static void test_cookie_value() {
  char value[40];
  TEST_ASSERT_TRUE(portal::cookieValue("sid=abc123", "sid", value, sizeof(value)));
  TEST_ASSERT_EQUAL_STRING("abc123", value);
  TEST_ASSERT_TRUE(portal::cookieValue("theme=dark; sid=abc123; other=1", "sid", value, sizeof(value)));
  TEST_ASSERT_EQUAL_STRING("abc123", value);
  TEST_ASSERT_TRUE(portal::cookieValue("xsid=no;sid=yes", "sid", value, sizeof(value)));
  TEST_ASSERT_EQUAL_STRING("yes", value);

  TEST_ASSERT_FALSE(portal::cookieValue("", "sid", value, sizeof(value)));
  TEST_ASSERT_FALSE(portal::cookieValue(NULL, "sid", value, sizeof(value)));
  TEST_ASSERT_FALSE(portal::cookieValue("xsid=no; sidx=no", "sid", value, sizeof(value)));
  TEST_ASSERT_FALSE(portal::cookieValue("sid", "sid", value, sizeof(value)));
  char small[4];
  TEST_ASSERT_FALSE(portal::cookieValue("sid=abc123", "sid", small, sizeof(small)));
  TEST_ASSERT_EQUAL_STRING("", small);
}

static void test_host_matches() {
  const char* const hosts[] = {"paradox32CTL", "paradox32CTL.local", "192.168.1.20", ""};
  const size_t count = sizeof(hosts) / sizeof(hosts[0]);
  TEST_ASSERT_TRUE(portal::hostMatches("192.168.1.20", hosts, count));
  TEST_ASSERT_TRUE(portal::hostMatches("192.168.1.20:80", hosts, count));
  TEST_ASSERT_TRUE(portal::hostMatches("paradox32ctl.local", hosts, count));
  TEST_ASSERT_TRUE(portal::hostMatches("PARADOX32CTL", hosts, count));

  TEST_ASSERT_FALSE(portal::hostMatches("", hosts, count));
  TEST_ASSERT_FALSE(portal::hostMatches(NULL, hosts, count));
  TEST_ASSERT_FALSE(portal::hostMatches("192.168.1.2", hosts, count));
  TEST_ASSERT_FALSE(portal::hostMatches("192.168.1.200", hosts, count));
  TEST_ASSERT_FALSE(portal::hostMatches("captive.apple.com", hosts, count));
  TEST_ASSERT_FALSE(portal::hostMatches("paradox32ctl.local.evil.example", hosts, count));
  TEST_ASSERT_FALSE(portal::hostMatches(":80", hosts, count));
}

// ---- PortalForm

static const portal::Field kServer = {"mqtt_server", "MQTT server", NULL, portal::FieldType::Text, true, 49, 0, 0};
static const portal::Field kPort = {"mqtt_port", "MQTT port", NULL, portal::FieldType::Number, true, 5, 1, 65535};
static const portal::Field kUser = {"mqtt_user", "MQTT user name", NULL, portal::FieldType::Text, false, 49, 0, 0};
static const portal::Field kSecret = {"mqtt_password", "MQTT password", "Help text", portal::FieldType::Password,
                                      false, 49, 0, 0};

static void test_check_field() {
  using portal::FieldProblem;
  TEST_ASSERT_TRUE(FieldProblem::None == portal::checkField(kServer, "broker.example"));
  TEST_ASSERT_TRUE(FieldProblem::Missing == portal::checkField(kServer, ""));
  TEST_ASSERT_TRUE(FieldProblem::None == portal::checkField(kUser, ""));
  TEST_ASSERT_TRUE(FieldProblem::TooLong == portal::checkField(kServer, std::string(50, 'a').c_str()));
  TEST_ASSERT_TRUE(FieldProblem::None == portal::checkField(kServer, std::string(49, 'a').c_str()));
  TEST_ASSERT_TRUE(FieldProblem::BadCharacter == portal::checkField(kUser, "two\nlines"));

  TEST_ASSERT_TRUE(FieldProblem::None == portal::checkField(kPort, "1883"));
  TEST_ASSERT_TRUE(FieldProblem::None == portal::checkField(kPort, "65535"));
  TEST_ASSERT_TRUE(FieldProblem::OutOfRange == portal::checkField(kPort, "0"));
  TEST_ASSERT_TRUE(FieldProblem::OutOfRange == portal::checkField(kPort, "65536"));
  TEST_ASSERT_TRUE(FieldProblem::NotANumber == portal::checkField(kPort, "18a3"));
  TEST_ASSERT_TRUE(FieldProblem::NotANumber == portal::checkField(kPort, "1 883"));
  TEST_ASSERT_TRUE(FieldProblem::NotANumber == portal::checkField(kPort, "-"));
  TEST_ASSERT_TRUE(FieldProblem::TooLong == portal::checkField(kPort, "188300"));
}

static void test_describe_problem() {
  char text[96];
  portal::describeProblem(kServer, portal::FieldProblem::Missing, text, sizeof(text));
  TEST_ASSERT_EQUAL_STRING("MQTT server is needed.", text);
  portal::describeProblem(kPort, portal::FieldProblem::OutOfRange, text, sizeof(text));
  TEST_ASSERT_EQUAL_STRING("MQTT port must be a number from 1 to 65535.", text);
  portal::describeProblem(kPort, portal::FieldProblem::None, text, sizeof(text));
  TEST_ASSERT_EQUAL_STRING("", text);
}

// ---- PortalHtml

static void collect(void* context, const char* data, size_t size) {
  static_cast<std::string*>(context)->append(data, size);
}

static bool contains(const std::string& html, const char* part) {
  return html.find(part) != std::string::npos;
}

static void test_writer_escapes_text() {
  std::string html;
  portal::HtmlWriter page(collect, &html);
  page.raw("<p>").text("<script>alert(\"x\")</script> & 'more'").raw("</p>");
  page.text(NULL).number(-42);
  page.flush();
  TEST_ASSERT_EQUAL_STRING("<p>&lt;script&gt;alert(&quot;x&quot;)&lt;/script&gt; &amp; &#39;more&#39;</p>-42", html.c_str());
}

static void test_writer_hands_on_long_pages_in_pieces() {
  std::string html;
  std::string expected;
  portal::HtmlWriter page(collect, &html);
  for (int i = 0; i < 400; i++) {
    page.raw("0123456789");
    expected += "0123456789";
    TEST_ASSERT_TRUE(expected.size() - html.size() <= 512);  // never more than the buffer is held back
  }
  page.flush();
  TEST_ASSERT_EQUAL(4000, html.size());
  TEST_ASSERT_TRUE(html == expected);
}

static void test_page_frame() {
  static const portal::NavItem nav[] = {{"/", "Status"}, {"/mqtt", "MQTT"}};
  portal::Frame frame = {"paradox32CTL", "abc1234", "MQTT", nav, 2, "/mqtt", kFormToken, 300, 0};
  std::string html;
  portal::HtmlWriter page(collect, &html);
  portal::writePageBegin(page, frame);
  portal::writePageEnd(page, frame);
  page.flush();
  TEST_ASSERT_TRUE(contains(html, "<title>MQTT - paradox32CTL</title>"));
  TEST_ASSERT_TRUE(contains(html, "href=\"/portal.css?v=abc1234\""));
  TEST_ASSERT_TRUE(contains(html, "<body data-lock=\"300\">"));
  TEST_ASSERT_TRUE(contains(html, "<a href=\"/\">Status</a>"));
  TEST_ASSERT_TRUE(contains(html, "<a href=\"/mqtt\" class=\"on\">MQTT</a>"));
  TEST_ASSERT_TRUE(contains(html, "action=\"/lock\""));
  TEST_ASSERT_TRUE(contains(html, kFormToken));
  TEST_ASSERT_FALSE(contains(html, "http-equiv"));
  TEST_ASSERT_TRUE(contains(html, "Firmware abc1234"));
  // Nothing inline: the content security policy would block it
  TEST_ASSERT_FALSE(contains(html, "style="));
  TEST_ASSERT_FALSE(contains(html, "onclick"));
}

static void test_locked_page_frame_has_no_menu_or_lock_button() {
  portal::Frame frame = {"paradox32CTL", "abc1234", "Saved", NULL, 0, NULL, NULL, 0, 15};
  std::string html;
  portal::HtmlWriter page(collect, &html);
  portal::writePageBegin(page, frame);
  page.flush();
  TEST_ASSERT_FALSE(contains(html, "<nav>"));
  TEST_ASSERT_FALSE(contains(html, "/lock"));
  TEST_ASSERT_TRUE(contains(html, "<meta http-equiv=\"refresh\" content=\"15;url=/\">"));
}

static void test_text_and_number_fields() {
  std::string html;
  portal::HtmlWriter page(collect, &html);
  portal::writeField(page, kServer, "broker\"><b>", false);
  portal::writeField(page, kPort, "1883", false);
  page.flush();
  TEST_ASSERT_TRUE(contains(html, "<span>MQTT server</span>"));
  TEST_ASSERT_TRUE(contains(html, "name=\"mqtt_server\" value=\"broker&quot;&gt;&lt;b&gt;\" maxlength=\"49\""));
  TEST_ASSERT_TRUE(contains(html, " required>"));
  TEST_ASSERT_TRUE(contains(html, "name=\"mqtt_port\" value=\"1883\" type=\"number\" inputmode=\"numeric\" min=\"1\" max=\"65535\""));
}

static void test_password_field_never_shows_the_saved_value() {
  std::string html;
  portal::HtmlWriter page(collect, &html);
  portal::writeField(page, kSecret, "the saved password", true);
  page.flush();
  TEST_ASSERT_FALSE(contains(html, "the saved password"));
  TEST_ASSERT_FALSE(contains(html, "value=\"the"));
  TEST_ASSERT_TRUE(contains(html, "type=\"password\" name=\"mqtt_password\""));
  TEST_ASSERT_TRUE(contains(html, "leave empty to keep it"));
  TEST_ASSERT_TRUE(contains(html, "name=\"mqtt_password_clear\""));
  TEST_ASSERT_TRUE(contains(html, "<small>Help text</small>"));

  html.clear();
  portal::writeField(page, kSecret, "", false);
  page.flush();
  TEST_ASSERT_FALSE(contains(html, "_clear"));  // nothing saved, nothing to remove
}

static std::string loginPage(const portal::LoginView& view) {
  std::string html;
  portal::HtmlWriter page(collect, &html);
  portal::writeLogin(page, view);
  page.flush();
  return html;
}

static void test_login_page() {
  std::string html = loginPage({portal::PasswordState::Set, true, false, 0, 5});
  TEST_ASSERT_TRUE(contains(html, "action=\"/login\""));
  TEST_ASSERT_TRUE(contains(html, "name=\"portal_password\""));
  TEST_ASSERT_TRUE(contains(html, "after 5 minutes"));
  TEST_ASSERT_FALSE(contains(html, "No portal password is set"));
  TEST_ASSERT_FALSE(contains(html, "isn&#39;t right"));

  html = loginPage({portal::PasswordState::Set, true, true, 0, 5});
  TEST_ASSERT_TRUE(contains(html, "isn&#39;t right"));

  html = loginPage({portal::PasswordState::NotSet, true, false, 0, 5});
  TEST_ASSERT_TRUE(contains(html, "No portal password is set"));
  TEST_ASSERT_TRUE(contains(html, "<form"));
}

static void test_login_page_without_a_form() {
  std::string html = loginPage({portal::PasswordState::Set, true, true, 42, 5});
  TEST_ASSERT_TRUE(contains(html, "Try again in 42 s"));
  TEST_ASSERT_FALSE(contains(html, "<form"));

  html = loginPage({portal::PasswordState::Unreadable, true, false, 0, 5});
  TEST_ASSERT_TRUE(contains(html, "can&#39;t read it"));
  TEST_ASSERT_FALSE(contains(html, "<form"));

  html = loginPage({portal::PasswordState::NotSet, false, false, 0, 5});
  TEST_ASSERT_TRUE(contains(html, "self-test failed"));
  TEST_ASSERT_FALSE(contains(html, "<form"));

  // Without the board's crypto no saved password can be read. That says nothing about the password: the advice
  // is to restart, not to erase the flash
  html = loginPage({portal::PasswordState::Unreadable, false, false, 0, 5});
  TEST_ASSERT_TRUE(contains(html, "Restart the bridge"));
  TEST_ASSERT_FALSE(contains(html, "erase"));
  TEST_ASSERT_FALSE(contains(html, "<form"));
}

static void test_new_password_fields() {
  std::string html;
  portal::HtmlWriter page(collect, &html);
  portal::writeNewPasswordFields(page, false);
  page.flush();
  TEST_ASSERT_TRUE(contains(html, "name=\"portal_password\""));
  TEST_ASSERT_TRUE(contains(html, "name=\"portal_password_repeat\""));
  TEST_ASSERT_TRUE(contains(html, "minlength=\"6\""));
  TEST_ASSERT_FALSE(contains(html, "portal_password_current"));

  html.clear();
  portal::writeNewPasswordFields(page, true);
  page.flush();
  TEST_ASSERT_TRUE(contains(html, "name=\"portal_password_current\""));
}

static void test_wifi_fields() {
  static const portal::WifiNetwork networks[] = {{"Home <5G>", -48, true}, {"Guests", -80, false}};
  portal::WifiView view = {"Home <5G>", networks, 2, true, NULL, NULL, "/wifi?scan=1"};
  std::string html;
  portal::HtmlWriter page(collect, &html);
  portal::writeWifiFields(page, view);
  page.flush();
  TEST_ASSERT_TRUE(contains(html, "<option value=\"keep\" selected>Keep \"Home &lt;5G&gt;\"</option>"));
  TEST_ASSERT_TRUE(contains(html, "<option value=\"ssid:Home &lt;5G&gt;\">Home &lt;5G&gt; (strong)</option>"));
  TEST_ASSERT_TRUE(contains(html, "<option value=\"ssid:Guests\">Guests (weak, open)</option>"));
  TEST_ASSERT_TRUE(contains(html, "<option value=\"other\">Another network...</option>"));
  TEST_ASSERT_TRUE(contains(html, "href=\"/wifi?scan=1\""));
  TEST_ASSERT_TRUE(contains(html, "name=\"wifi_ssid\""));
  TEST_ASSERT_TRUE(contains(html, "name=\"wifi_password\""));
  TEST_ASSERT_FALSE(contains(html, "<5G>"));

  // A rejected form shows the posted choice again
  view.chosen = "ssid:Guests";
  html.clear();
  portal::writeWifiFields(page, view);
  page.flush();
  TEST_ASSERT_TRUE(contains(html, "<option value=\"keep\">"));
  TEST_ASSERT_TRUE(contains(html, "<option value=\"ssid:Guests\" selected>"));
}

static void test_wifi_fields_without_a_saved_network() {
  static const portal::WifiNetwork networks[] = {{"Home", -48, true}, {"Guests", -80, false}};
  portal::WifiView view = {"", networks, 2, true, NULL, NULL, "/setup?scan=1"};
  std::string html;
  portal::HtmlWriter page(collect, &html);
  portal::writeWifiFields(page, view);
  page.flush();
  TEST_ASSERT_FALSE(contains(html, "value=\"keep\""));
  TEST_ASSERT_TRUE(contains(html, "<option value=\"ssid:Home\" selected>"));  // the strongest one

  view.networkCount = 0;
  view.typedSsid = "Hidden one";
  html.clear();
  portal::writeWifiFields(page, view);
  page.flush();
  TEST_ASSERT_TRUE(contains(html, "<option value=\"other\" selected>"));
  TEST_ASSERT_TRUE(contains(html, "No networks found."));
  TEST_ASSERT_TRUE(contains(html, "value=\"Hidden one\""));
}

static std::string statusPage(const portal::StatusView& view) {
  std::string html;
  portal::HtmlWriter page(collect, &html);
  portal::writeStatus(page, view);
  page.flush();
  return html;
}

static void test_status_page() {
  portal::BrokerView brokers[] = {
      {"MQTT broker (unencrypted)", true, "broker.example", "1883", true, NULL, NULL, false},
      {"MQTT broker (encrypted)", false, "", "8883", false, NULL, NULL, false},
  };
  portal::StatusView view = {93784, 150 * 1024, false, "Home", -67, "192.168.1.20", "paradox32CTL",
                             brokers,  2,       "MG5050", "4.92 (build 4)"};
  std::string html = statusPage(view);
  TEST_ASSERT_TRUE(contains(html, "<dd>1 d 2 h</dd>"));
  TEST_ASSERT_TRUE(contains(html, "<dd>150 KB</dd>"));
  TEST_ASSERT_TRUE(contains(html, "<dd>good (-67 dBm)</dd>"));
  TEST_ASSERT_TRUE(contains(html, "<h2>MQTT broker (unencrypted)</h2>"));
  TEST_ASSERT_TRUE(contains(html, "<dd>broker.example:1883</dd>"));
  TEST_ASSERT_TRUE(contains(html, "<dd>Connected</dd>"));
  TEST_ASSERT_TRUE(contains(html, "<h2>MQTT broker (encrypted)</h2>"));
  TEST_ASSERT_TRUE(contains(html, "<dd>Switched off</dd>"));
  TEST_ASSERT_TRUE(contains(html, "<dd>MG5050</dd>"));
  TEST_ASSERT_FALSE(contains(html, "class=\"note"));

  brokers[0].connected = false;
  view.panelModel = NULL;
  html = statusPage(view);
  TEST_ASSERT_TRUE(contains(html, "MQTT broker (unencrypted): not connected. The bridge keeps trying."));
  TEST_ASSERT_TRUE(contains(html, "<dd>Not connected</dd>"));
  TEST_ASSERT_TRUE(contains(html, "Not known yet"));

  // On the setup access point the bridge isn't on a network: no point in saying it isn't connected
  view.setupMode = true;
  TEST_ASSERT_FALSE(contains(statusPage(view), "class=\"note"));
  view.setupMode = false;

  brokers[0].on = false;
  html = statusPage(view);
  TEST_ASSERT_TRUE(contains(html, "No MQTT connection is switched on"));
}

static void test_status_page_with_two_brokers() {
  portal::BrokerView brokers[] = {
      {"MQTT broker (unencrypted)", true, "192.0.2.10", "1883", true, NULL, NULL, false},
      {"MQTT broker (encrypted)", true, "broker.example", "8883", false,
       "The broker didn't accept the user name or the password.", "From the settings, valid until 2027-03-09", false},
  };
  portal::StatusView view = {60, 150 * 1024, false, "Home", -50, "192.168.1.20", "paradox32CTL",
                             brokers, 2, NULL, NULL};
  std::string html = statusPage(view);
  TEST_ASSERT_TRUE(contains(html, "<dd>192.0.2.10:1883</dd>"));
  TEST_ASSERT_TRUE(contains(html, "<dd>broker.example:8883</dd>"));
  // Only the one that is down gets a note, with the reason
  TEST_ASSERT_FALSE(contains(html, "MQTT broker (unencrypted): not connected"));
  TEST_ASSERT_TRUE(contains(html, "MQTT broker (encrypted): not connected. The broker didn&#39;t accept the user "
                                  "name or the password."));
  TEST_ASSERT_TRUE(contains(html, "<dt>Certificate</dt><dd>From the settings, valid until 2027-03-09</dd>"));
  TEST_ASSERT_FALSE(contains(html, "expires soon"));

  // A certificate that needs attention is at the top as well
  brokers[1].connected = true;
  brokers[1].problem = "";
  brokers[1].certificate = "From the settings, valid until 2027-03-09 (12 days left)";
  brokers[1].certificateWarning = true;
  html = statusPage(view);
  TEST_ASSERT_TRUE(contains(html, "class=\"note warn\">MQTT broker (encrypted): the certificate expires soon. From "
                                  "the settings, valid until 2027-03-09 (12 days left).</p>"));
  TEST_ASSERT_FALSE(contains(html, "not connected"));

  // A switched-on connection without a server
  brokers[1].server = "";
  TEST_ASSERT_TRUE(contains(statusPage(view), "<dd>Not set</dd>"));
}

static void test_zone_row() {
  static const char* const kinds[] = {"Not specified", "Motion", "Door"};
  portal::ZoneRow row = {3, "Zone <A>", true, kinds, 3, 1};
  std::string html;
  portal::HtmlWriter page(collect, &html);
  portal::writeZoneRow(page, row);
  page.flush();
  // Listed by its number, with its label
  TEST_ASSERT_TRUE(contains(html, "<b>Zone 3</b> Zone &lt;A&gt;</span>"));
  TEST_ASSERT_TRUE(contains(html, "<input type=\"checkbox\" name=\"zone3\" value=\"1\" checked>"));
  TEST_ASSERT_TRUE(contains(html, "<select name=\"kind3\" aria-label=\"Sensor kind of zone 3\">"));
  TEST_ASSERT_TRUE(contains(html, "<option value=\"0\">Not specified</option>"));
  TEST_ASSERT_TRUE(contains(html, "<option value=\"1\" selected>Motion</option>"));
  TEST_ASSERT_TRUE(contains(html, "<option value=\"2\">Door</option>"));
  TEST_ASSERT_FALSE(contains(html, "<A>"));
  TEST_ASSERT_FALSE(contains(html, "style="));

  // Switched off, and without a label yet: the number alone
  portal::ZoneRow other = {12, "", false, kinds, 3, 0};
  html.clear();
  portal::writeZoneRow(page, other);
  page.flush();
  TEST_ASSERT_TRUE(contains(html, "<input type=\"checkbox\" name=\"zone12\" value=\"1\">"));
  TEST_ASSERT_TRUE(contains(html, "<span><b>Zone 12</b></span>"));
  TEST_ASSERT_TRUE(contains(html, "<option value=\"0\" selected>Not specified</option>"));
  other.label = NULL;
  html.clear();
  portal::writeZoneRow(page, other);
  page.flush();
  TEST_ASSERT_TRUE(contains(html, "<span><b>Zone 12</b></span>"));
}

static void test_zone_field_names() {
  char name[16];
  portal::zoneFieldName(name, sizeof(name), portal::kFieldZonePrefix, 3);
  TEST_ASSERT_EQUAL_STRING("zone3", name);
  portal::zoneFieldName(name, sizeof(name), portal::kFieldZoneKindPrefix, 32);
  TEST_ASSERT_EQUAL_STRING("kind32", name);
}

static void test_saved_page() {
  std::string html;
  portal::HtmlWriter page(collect, &html);
  portal::writeSaved(page, "The MQTT settings are saved.", true);
  page.flush();
  TEST_ASSERT_TRUE(contains(html, "The MQTT settings are saved."));
  TEST_ASSERT_TRUE(contains(html, "restarting"));
  TEST_ASSERT_TRUE(contains(html, "href=\"/login\""));
}

// ---- Checkboxes and certificates

static const char kPem[] =
    "-----BEGIN CERTIFICATE-----\n"
    "TUFERSBVUCBCWVRFUyBGT1IgQSBURVNUIE9OTFk6IE5PVCBBIFJFQUwgQ0VSVA==\n"
    "QU5PVEhFUiBMSU5FIE9GIEJBU0U2NA==\n"
    "-----END CERTIFICATE-----";

static const portal::Field kSwitch = {"mqtt_tls", "Use the encrypted connection", "Help text",
                                      portal::FieldType::Checkbox, false, 1, 0, 0};
static const portal::Field kCertificates = {"mqtt_tls_cert", "Broker's certificate", "Help text",
                                            portal::FieldType::Certificates, false, 4096, 0, 0};

static void test_checkbox_values() {
  using portal::FieldProblem;
  TEST_ASSERT_TRUE(portal::checkboxOn("1"));
  TEST_ASSERT_FALSE(portal::checkboxOn("0"));
  TEST_ASSERT_FALSE(portal::checkboxOn(""));
  TEST_ASSERT_FALSE(portal::checkboxOn("on"));
  TEST_ASSERT_FALSE(portal::checkboxOn(NULL));
  TEST_ASSERT_TRUE(FieldProblem::None == portal::checkField(kSwitch, "1"));
  TEST_ASSERT_TRUE(FieldProblem::None == portal::checkField(kSwitch, "0"));
  TEST_ASSERT_TRUE(FieldProblem::None == portal::checkField(kSwitch, ""));  // not ticked: nothing is posted
  TEST_ASSERT_TRUE(FieldProblem::BadCharacter == portal::checkField(kSwitch, "yes"));
}

static void test_looks_like_certificates() {
  TEST_ASSERT_TRUE(portal::looksLikeCertificates(kPem));
  std::string two = std::string(kPem) + "\n" + kPem + "\n";
  TEST_ASSERT_TRUE(portal::looksLikeCertificates(two.c_str()));
  // As a browser posts a text box, and with the odd empty line and space
  TEST_ASSERT_TRUE(portal::looksLikeCertificates("\r\n  -----BEGIN CERTIFICATE-----\r\nQUJD\r\n\r\nREVG \r\n"
                                                 "-----END CERTIFICATE-----\r\n\r\n"));

  TEST_ASSERT_FALSE(portal::looksLikeCertificates(""));
  TEST_ASSERT_FALSE(portal::looksLikeCertificates("QUJD"));                                         // no frame
  TEST_ASSERT_FALSE(portal::looksLikeCertificates("-----BEGIN CERTIFICATE-----\nQUJD\n"));          // no end
  TEST_ASSERT_FALSE(portal::looksLikeCertificates("-----BEGIN CERTIFICATE-----\n"
                                                  "-----END CERTIFICATE-----"));                    // empty
  TEST_ASSERT_FALSE(portal::looksLikeCertificates("-----BEGIN CERTIFICATE-----\nQU JD\n"
                                                  "-----END CERTIFICATE-----"));                    // not base64
  TEST_ASSERT_FALSE(portal::looksLikeCertificates("-----BEGIN CERTIFICATE-----\nQUJD\n"
                                                  "-----END CERTIFICATE-----\nmore text"));         // something after
  TEST_ASSERT_FALSE(portal::looksLikeCertificates("subject=CN=broker\n-----BEGIN CERTIFICATE-----\nQUJD\n"
                                                  "-----END CERTIFICATE-----"));                    // ...or before
  TEST_ASSERT_FALSE(portal::looksLikeCertificates("-----BEGIN X509 CRL-----\nQUJD\n-----END X509 CRL-----"));
}

static void test_check_certificates_field() {
  using portal::FieldProblem;
  TEST_ASSERT_TRUE(FieldProblem::None == portal::checkField(kCertificates, ""));  // not required
  TEST_ASSERT_TRUE(FieldProblem::None == portal::checkField(kCertificates, kPem));
  TEST_ASSERT_TRUE(FieldProblem::NotCertificates == portal::checkField(kCertificates, "not a certificate"));
  TEST_ASSERT_TRUE(FieldProblem::PrivateKey ==
                   portal::checkField(kCertificates, "-----BEGIN PRIVATE KEY-----\nQUJD\n-----END PRIVATE KEY-----"));
  TEST_ASSERT_TRUE(FieldProblem::PrivateKey ==
                   portal::checkField(kCertificates, (std::string(kPem) + "\n-----BEGIN EC PRIVATE KEY-----\nQUJD\n"
                                                                          "-----END EC PRIVATE KEY-----")
                                                         .c_str()));
  std::string tooLong = "-----BEGIN CERTIFICATE-----\n" + std::string(4096, 'A') + "\n-----END CERTIFICATE-----";
  TEST_ASSERT_TRUE(FieldProblem::TooLong == portal::checkField(kCertificates, tooLong.c_str()));

  char text[160];
  portal::describeProblem(kCertificates, FieldProblem::NotCertificates, text, sizeof(text));
  TEST_ASSERT_NOT_NULL(strstr(text, "BEGIN CERTIFICATE"));
  TEST_ASSERT_TRUE(strlen(text) < sizeof(text) - 1);  // fits the portal's message
  portal::describeProblem(kCertificates, FieldProblem::PrivateKey, text, sizeof(text));
  TEST_ASSERT_NOT_NULL(strstr(text, "private key"));
}

static void test_tidy_pem() {
  char text[] = "\r\n  -----BEGIN CERTIFICATE-----\r\nQUJD \r\n\r\n\tREVG\r\n-----END CERTIFICATE-----\r\n\r\n";
  portal::tidyPem(text);
  TEST_ASSERT_EQUAL_STRING("-----BEGIN CERTIFICATE-----\nQUJD\nREVG\n-----END CERTIFICATE-----", text);

  char tidy[sizeof(kPem)];
  strcpy(tidy, kPem);
  portal::tidyPem(tidy);
  TEST_ASSERT_EQUAL_STRING(kPem, tidy);  // nothing to do

  char empty[] = " \r\n ";
  portal::tidyPem(empty);
  TEST_ASSERT_EQUAL_STRING("", empty);
}

static void test_checkbox_field() {
  std::string html;
  portal::HtmlWriter page(collect, &html);
  portal::writeField(page, kSwitch, "1", false);
  page.flush();
  TEST_ASSERT_TRUE(contains(html, "<input type=\"checkbox\" name=\"mqtt_tls\" value=\"1\" checked>"));
  TEST_ASSERT_TRUE(contains(html, "Use the encrypted connection</label>"));
  TEST_ASSERT_TRUE(contains(html, "<small>Help text</small>"));

  html.clear();
  portal::writeField(page, kSwitch, "0", false);
  page.flush();
  TEST_ASSERT_TRUE(contains(html, "name=\"mqtt_tls\" value=\"1\">"));
  TEST_ASSERT_FALSE(contains(html, "checked"));
}

static void test_hidden_field() {
  std::string html;
  portal::HtmlWriter page(collect, &html);
  portal::writeHidden(page, "form", "add");
  portal::writeHidden(page, "user", "a\"><b>");
  page.flush();
  TEST_ASSERT_TRUE(contains(html, "<input type=\"hidden\" name=\"form\" value=\"add\">"));
  // A value can't end its attribute
  TEST_ASSERT_TRUE(contains(html, "name=\"user\" value=\"a&quot;&gt;&lt;b&gt;\">"));
  TEST_ASSERT_FALSE(contains(html, "<b>"));
}

static void test_checks() {
  std::string html;
  portal::HtmlWriter page(collect, &html);
  portal::writeChecksBegin(page, "May <do>");
  portal::writeCheck(page, "may0", "Disarm", true);
  portal::writeCheck(page, "may1", "Arm & more", false);
  portal::writeChecksEnd(page);
  page.flush();
  TEST_ASSERT_TRUE(contains(html, "<div class=\"field\"><span>May &lt;do&gt;</span><div class=\"checks\">"));
  TEST_ASSERT_TRUE(
      contains(html, "<label class=\"check\"><input type=\"checkbox\" name=\"may0\" value=\"1\" checked>Disarm</label>"));
  TEST_ASSERT_TRUE(contains(html, "name=\"may1\" value=\"1\">Arm &amp; more</label>"));
  TEST_ASSERT_TRUE(contains(html, "</label></div></div>"));
  TEST_ASSERT_FALSE(contains(html, "style="));
  // The style sheet lays them out
  TEST_ASSERT_TRUE(contains(portal::kStyleSheet, ".checks{"));
}

static void test_certificates_field() {
  std::string html;
  portal::HtmlWriter page(collect, &html);
  portal::writeField(page, kCertificates, kPem, false);
  page.flush();
  TEST_ASSERT_TRUE(contains(html, "<textarea name=\"mqtt_tls_cert\" maxlength=\"4096\""));
  TEST_ASSERT_TRUE(contains(html, (std::string(">\n") + kPem + "</textarea>").c_str()));
  TEST_ASSERT_FALSE(contains(html, " required"));

  // Whatever is in it stays text
  html.clear();
  portal::writeField(page, kCertificates, "</textarea><script>alert(1)</script>", false);
  page.flush();
  TEST_ASSERT_FALSE(contains(html, "<script>"));
  TEST_ASSERT_TRUE(contains(html, "&lt;/textarea&gt;"));
}

// ---- SealedText

static void test_sealed_text_round_trip() {
  FakeCrypto crypto;
  char stored[portal::kSealedLabelMaxLength * 2 + 512];
  char opened[50];
  TEST_ASSERT_TRUE(portal::sealText(crypto, "mqtt-login", "mqtt_password", "s3cret pass", 49, stored, sizeof(stored)));
  TEST_ASSERT_EQUAL(portal::sealedTextLength("mqtt_password", 49), strlen(stored));
  TEST_ASSERT_NULL(strstr(stored, "s3cret"));
  TEST_ASSERT_TRUE(portal::unsealText(crypto, "mqtt-login", "mqtt_password", stored, 49, opened, sizeof(opened)));
  TEST_ASSERT_EQUAL_STRING("s3cret pass", opened);

  // The empty text and the longest one
  TEST_ASSERT_TRUE(portal::sealText(crypto, "mqtt-login", "mqtt_password", "", 49, stored, sizeof(stored)));
  TEST_ASSERT_TRUE(portal::unsealText(crypto, "mqtt-login", "mqtt_password", stored, 49, opened, sizeof(opened)));
  TEST_ASSERT_EQUAL_STRING("", opened);
  std::string longest(49, 'x');
  TEST_ASSERT_TRUE(
      portal::sealText(crypto, "mqtt-login", "mqtt_password", longest.c_str(), 49, stored, sizeof(stored)));
  TEST_ASSERT_TRUE(portal::unsealText(crypto, "mqtt-login", "mqtt_password", stored, 49, opened, sizeof(opened)));
  TEST_ASSERT_EQUAL_STRING(longest.c_str(), opened);
}

static void test_sealed_text_hides_the_length() {
  FakeCrypto crypto;
  char shortOne[512];
  char longOne[512];
  TEST_ASSERT_TRUE(portal::sealText(crypto, "mqtt-login", "mqtt_password", "a", 49, shortOne, sizeof(shortOne)));
  TEST_ASSERT_TRUE(portal::sealText(crypto, "mqtt-login", "mqtt_password", std::string(49, 'a').c_str(), 49, longOne,
                                    sizeof(longOne)));
  TEST_ASSERT_EQUAL(strlen(shortOne), strlen(longOne));
  // The same text is stored differently each time
  char again[512];
  TEST_ASSERT_TRUE(portal::sealText(crypto, "mqtt-login", "mqtt_password", "a", 49, again, sizeof(again)));
  TEST_ASSERT_TRUE(strcmp(shortOne, again) != 0);
}

static void test_sealed_text_opens_only_where_it_belongs() {
  FakeCrypto crypto;
  char stored[512];
  char opened[50] = "left over";
  TEST_ASSERT_TRUE(portal::sealText(crypto, "mqtt-login", "mqtt_password", "s3cret", 49, stored, sizeof(stored)));

  // Not in another setting's place: a password must not show up where a user name is shown. Labels of the same
  // length, so only the label itself tells them apart.
  TEST_ASSERT_FALSE(portal::unsealText(crypto, "mqtt-login", "mqtt_passwore", stored, 49, opened, sizeof(opened)));
  TEST_ASSERT_EQUAL_STRING("", opened);
  TEST_ASSERT_FALSE(portal::unsealText(crypto, "another-purpose", "mqtt_password", stored, 49, opened, sizeof(opened)));
  // A label that is the start of the right one, and one that starts with it
  TEST_ASSERT_FALSE(portal::unsealText(crypto, "mqtt-login", "mqtt_passwor", stored, 49, opened, sizeof(opened)));
  TEST_ASSERT_FALSE(portal::unsealText(crypto, "mqtt-login", "mqtt_password2", stored, 49, opened, sizeof(opened)));

  FakeCrypto otherBoard;
  otherBoard.boardKey = 0x33;
  TEST_ASSERT_FALSE(portal::unsealText(otherBoard, "mqtt-login", "mqtt_password", stored, 49, opened, sizeof(opened)));

  // Changed, cut short, or not sealed at all (a password an older firmware left as plain text)
  std::string changed = stored;
  changed[40] = changed[40] == '0' ? '1' : '0';
  TEST_ASSERT_FALSE(
      portal::unsealText(crypto, "mqtt-login", "mqtt_password", changed.c_str(), 49, opened, sizeof(opened)));
  std::string cut(stored, strlen(stored) - 2);
  TEST_ASSERT_FALSE(portal::unsealText(crypto, "mqtt-login", "mqtt_password", cut.c_str(), 49, opened, sizeof(opened)));
  TEST_ASSERT_FALSE(portal::unsealText(crypto, "mqtt-login", "mqtt_password", "s3cret", 49, opened, sizeof(opened)));
  TEST_ASSERT_FALSE(portal::unsealText(crypto, "mqtt-login", "mqtt_password", NULL, 49, opened, sizeof(opened)));

  TEST_ASSERT_TRUE(portal::unsealText(crypto, "mqtt-login", "mqtt_password", stored, 49, opened, sizeof(opened)));
  TEST_ASSERT_EQUAL_STRING("s3cret", opened);
}

static void test_sealed_text_survives_a_change_of_the_longest_length() {
  FakeCrypto crypto;
  char stored[512];
  char opened[129] = "left over";

  // Sealed when 49 bytes were the most: opens when more are allowed, and when fewer are but it still fits
  TEST_ASSERT_TRUE(portal::sealText(crypto, "mqtt-login", "mqtt_password", "s3cret pass", 49, stored, sizeof(stored)));
  TEST_ASSERT_TRUE(portal::unsealText(crypto, "mqtt-login", "mqtt_password", stored, 128, opened, sizeof(opened)));
  TEST_ASSERT_EQUAL_STRING("s3cret pass", opened);
  TEST_ASSERT_TRUE(portal::unsealText(crypto, "mqtt-login", "mqtt_password", stored, 11, opened, sizeof(opened)));
  TEST_ASSERT_EQUAL_STRING("s3cret pass", opened);
  // ...but not when it is too long for what is allowed now: never cut short
  TEST_ASSERT_FALSE(portal::unsealText(crypto, "mqtt-login", "mqtt_password", stored, 10, opened, sizeof(opened)));
  TEST_ASSERT_EQUAL_STRING("", opened);

  // The longest text of the longest length
  std::string longest(128, 'x');
  TEST_ASSERT_TRUE(
      portal::sealText(crypto, "mqtt-login", "mqtt_password", longest.c_str(), 128, stored, sizeof(stored)));
  TEST_ASSERT_TRUE(portal::unsealText(crypto, "mqtt-login", "mqtt_password", stored, 128, opened, sizeof(opened)));
  TEST_ASSERT_EQUAL_STRING(longest.c_str(), opened);
  TEST_ASSERT_FALSE(portal::unsealText(crypto, "mqtt-login", "mqtt_password", stored, 49, opened, sizeof(opened)));
}

static void test_sealed_text_needs_working_crypto_and_room() {
  FakeCrypto crypto;
  char stored[512];
  char opened[50];
  TEST_ASSERT_FALSE(portal::sealText(crypto, "mqtt-login", "mqtt_password", std::string(50, 'x').c_str(), 49, stored,
                                     sizeof(stored)));                                           // text too long
  TEST_ASSERT_FALSE(portal::sealText(crypto, "mqtt-login", "mqtt_password", "x", 49, stored, 100));  // out too small
  TEST_ASSERT_FALSE(portal::sealText(crypto, "mqtt-login", "", "x", 49, stored, sizeof(stored)));    // no label
  TEST_ASSERT_FALSE(portal::sealText(crypto, "mqtt-login", std::string(33, 'l').c_str(), "x", 49, stored,
                                     sizeof(stored)));                                           // label too long
  TEST_ASSERT_FALSE(portal::sealText(crypto, "mqtt-login", "mqtt_password", "x", 129, stored, sizeof(stored)));

  TEST_ASSERT_TRUE(portal::sealText(crypto, "mqtt-login", "mqtt_password", "x", 49, stored, sizeof(stored)));
  // out too small
  TEST_ASSERT_FALSE(portal::unsealText(crypto, "mqtt-login", "mqtt_password", stored, 49, opened, 49));
  crypto.failing = true;
  TEST_ASSERT_FALSE(portal::unsealText(crypto, "mqtt-login", "mqtt_password", stored, 49, opened, sizeof(opened)));
  TEST_ASSERT_FALSE(portal::sealText(crypto, "mqtt-login", "mqtt_password", "x", 49, stored, sizeof(stored)));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_hex_round_trip);
  RUN_TEST(test_hex_rejects_bad_text);
  RUN_TEST(test_same_bytes_and_wipe);
  RUN_TEST(test_character_count);
  RUN_TEST(test_session_starts_locked);
  RUN_TEST(test_session_unlock_and_lock);
  RUN_TEST(test_session_locks_when_idle);
  RUN_TEST(test_session_locks_after_longest_time);
  RUN_TEST(test_session_survives_millis_wrap);
  RUN_TEST(test_new_unlock_replaces_the_old_one);
  RUN_TEST(test_wrong_passwords_make_the_next_try_wait);
  RUN_TEST(test_wait_has_a_longest_time);
  RUN_TEST(test_unlock_forgets_wrong_passwords);
  RUN_TEST(test_new_password_rules);
  RUN_TEST(test_stored_password_matches_only_the_password);
  RUN_TEST(test_same_password_is_stored_differently_each_time);
  RUN_TEST(test_stored_password_is_unreadable_when_changed_or_from_another_board);
  RUN_TEST(test_stored_password_needs_working_crypto_and_room);
  RUN_TEST(test_cookie_value);
  RUN_TEST(test_host_matches);
  RUN_TEST(test_check_field);
  RUN_TEST(test_describe_problem);
  RUN_TEST(test_writer_escapes_text);
  RUN_TEST(test_writer_hands_on_long_pages_in_pieces);
  RUN_TEST(test_page_frame);
  RUN_TEST(test_locked_page_frame_has_no_menu_or_lock_button);
  RUN_TEST(test_text_and_number_fields);
  RUN_TEST(test_password_field_never_shows_the_saved_value);
  RUN_TEST(test_login_page);
  RUN_TEST(test_login_page_without_a_form);
  RUN_TEST(test_new_password_fields);
  RUN_TEST(test_wifi_fields);
  RUN_TEST(test_wifi_fields_without_a_saved_network);
  RUN_TEST(test_status_page);
  RUN_TEST(test_status_page_with_two_brokers);
  RUN_TEST(test_zone_row);
  RUN_TEST(test_zone_field_names);
  RUN_TEST(test_saved_page);
  RUN_TEST(test_checkbox_values);
  RUN_TEST(test_looks_like_certificates);
  RUN_TEST(test_check_certificates_field);
  RUN_TEST(test_tidy_pem);
  RUN_TEST(test_checkbox_field);
  RUN_TEST(test_hidden_field);
  RUN_TEST(test_checks);
  RUN_TEST(test_certificates_field);
  RUN_TEST(test_sealed_text_round_trip);
  RUN_TEST(test_sealed_text_hides_the_length);
  RUN_TEST(test_sealed_text_opens_only_where_it_belongs);
  RUN_TEST(test_sealed_text_survives_a_change_of_the_longest_length);
  RUN_TEST(test_sealed_text_needs_working_crypto_and_room);
  return UNITY_END();
}
