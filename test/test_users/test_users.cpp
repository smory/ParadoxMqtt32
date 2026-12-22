// Tests for lib/UserCore. They run on the computer: pio test -e native
#include <PortalText.h>
#include <UserTotp.h>
#include <string.h>
#include <string>
#include <unity.h>

void setUp() {}
void tearDown() {}

// ---- UserTotp: SHA-1 and HMAC-SHA1

static std::string hex(const uint8_t* data, size_t size) {
  std::string text(2 * size, ' ');
  portal::toHex(data, size, &text[0]);
  return text;
}

static std::string sha1Of(const std::string& message) {
  uint8_t hash[usercore::kSha1Size];
  usercore::sha1(reinterpret_cast<const uint8_t*>(message.data()), message.size(), hash);
  return hex(hash, sizeof(hash));
}

static std::string hmacOf(const std::string& key, const std::string& message) {
  uint8_t hash[usercore::kSha1Size];
  usercore::hmacSha1(reinterpret_cast<const uint8_t*>(key.data()), key.size(),
                     reinterpret_cast<const uint8_t*>(message.data()), message.size(), hash);
  return hex(hash, sizeof(hash));
}

static void test_sha1_known_answers() {
  // FIPS 180 examples
  TEST_ASSERT_EQUAL_STRING("da39a3ee5e6b4b0d3255bfef95601890afd80709", sha1Of("").c_str());
  TEST_ASSERT_EQUAL_STRING("a9993e364706816aba3e25717850c26c9cd0d89d", sha1Of("abc").c_str());
  TEST_ASSERT_EQUAL_STRING("84983e441c3bd26ebaae4aa1f95129e5e54670f1",
                           sha1Of("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq").c_str());
  // Lengths around the block's end, where the padding moves into a second block
  TEST_ASSERT_EQUAL_STRING("c1c8bbdc22796e28c0e15163d20899b65621d65a", sha1Of(std::string(55, 'a')).c_str());
  TEST_ASSERT_EQUAL_STRING("c2db330f6083854c99d4b5bfb6e8f29f201be699", sha1Of(std::string(56, 'a')).c_str());
  TEST_ASSERT_EQUAL_STRING("0098ba824b5c16427bd7a1122a5a442a25ec644d", sha1Of(std::string(64, 'a')).c_str());
}

static void test_hmac_sha1_known_answers() {
  // RFC 2202, test cases 1, 2, 3 and 6
  TEST_ASSERT_EQUAL_STRING("b617318655057264e28bc0b6fb378c8ef146be00",
                           hmacOf(std::string(20, '\x0b'), "Hi There").c_str());
  TEST_ASSERT_EQUAL_STRING("effcdf6ae5eb2fa2d27416d5f184df9c259a7c79",
                           hmacOf("Jefe", "what do ya want for nothing?").c_str());
  TEST_ASSERT_EQUAL_STRING("125d7342b9ac11cd91a39af48aa17b4f63f175d3",
                           hmacOf(std::string(20, '\xaa'), std::string(50, '\xdd')).c_str());
  // A key longer than a block counts as its hash
  TEST_ASSERT_EQUAL_STRING(
      "aa4ae5e15272d00e95705637ce8a3b55ed402112",
      hmacOf(std::string(80, '\xaa'), "Test Using Larger Than Block-Size Key - Hash Key First").c_str());
}

// ---- UserTotp: one-time codes

static const uint8_t kRfcKey[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9', '0',
                                  '1', '2', '3', '4', '5', '6', '7', '8', '9', '0'};

static std::string codeOfStep(const uint8_t* key, size_t keySize, uint64_t step) {
  char code[usercore::kOtpDigits + 1];
  usercore::formatOtpCode(usercore::otpCode(key, keySize, step), code);
  return code;
}

static void test_codes_of_rfc_4226() {
  // Appendix D: the codes of counters 0 to 9
  static const char* const kCodes[] = {"755224", "287082", "359152", "969429", "338314",
                                       "254676", "287922", "162583", "399871", "520489"};
  for (uint64_t counter = 0; counter < 10; counter++) {
    TEST_ASSERT_EQUAL_STRING(kCodes[counter], codeOfStep(kRfcKey, sizeof(kRfcKey), counter).c_str());
  }
}

static void test_codes_of_rfc_6238() {
  // Appendix B (SHA-1) gives eight digits: the last six of them are the six-digit code
  struct Vector {
    uint64_t time;
    const char* code;
  };
  static const Vector kVectors[] = {
      {59, "287082"},         {1111111109, "081804"}, {1111111111, "050471"},
      {1234567890, "005924"}, {2000000000, "279037"}, {20000000000ull, "353130"},
  };
  for (const Vector& vector : kVectors) {
    TEST_ASSERT_EQUAL_STRING(vector.code,
                             codeOfStep(kRfcKey, sizeof(kRfcKey), usercore::otpStep(vector.time)).c_str());
  }
  TEST_ASSERT_TRUE(usercore::otpSelfTest());
}

static void test_time_steps() {
  TEST_ASSERT_EQUAL_UINT32(0, usercore::otpStep(0));
  TEST_ASSERT_EQUAL_UINT32(0, usercore::otpStep(29));
  TEST_ASSERT_EQUAL_UINT32(1, usercore::otpStep(30));
  TEST_ASSERT_EQUAL_UINT32(37037036, usercore::otpStep(1111111109));
  TEST_ASSERT_EQUAL_UINT32(37037037, usercore::otpStep(1111111110));
}

static void test_code_text() {
  char code[usercore::kOtpDigits + 1];
  usercore::formatOtpCode(5924, code);
  TEST_ASSERT_EQUAL_STRING("005924", code);  // leading zeros belong to the code
  usercore::formatOtpCode(0, code);
  TEST_ASSERT_EQUAL_STRING("000000", code);
  usercore::formatOtpCode(999999, code);
  TEST_ASSERT_EQUAL_STRING("999999", code);

  TEST_ASSERT_TRUE(usercore::looksLikeOtpCode("005924"));
  const char* const bad[] = {"", "12345", "1234567", "12345a", " 23456", "12 456", "-12345"};
  for (const char* text : bad) {
    TEST_ASSERT_FALSE_MESSAGE(usercore::looksLikeOtpCode(text), text);
  }
  TEST_ASSERT_FALSE(usercore::looksLikeOtpCode(NULL));
}

// ---- UserTotp: Base32

static std::string base32Of(const std::string& bytes) {
  std::string text(usercore::base32Length(bytes.size()) + 1, ' ');
  usercore::base32Encode(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &text[0]);
  return text.c_str();
}

static void test_base32_of_rfc_4648() {
  struct Vector {
    const char* bytes;
    const char* text;
  };
  static const Vector kVectors[] = {
      {"", ""},           {"f", "MY"},           {"fo", "MZXQ"},           {"foo", "MZXW6"},
      {"foob", "MZXW6YQ"}, {"fooba", "MZXW6YTB"}, {"foobar", "MZXW6YTBOI"},
  };
  for (const Vector& vector : kVectors) {
    TEST_ASSERT_EQUAL_STRING(vector.text, base32Of(vector.bytes).c_str());
    TEST_ASSERT_EQUAL(strlen(vector.text), usercore::base32Length(strlen(vector.bytes)));

    uint8_t back[8];
    size_t length = 99;
    TEST_ASSERT_TRUE(usercore::base32Decode(vector.text, back, sizeof(back), &length));
    TEST_ASSERT_EQUAL(strlen(vector.bytes), length);
    TEST_ASSERT_EQUAL_STRING(vector.bytes, std::string(reinterpret_cast<const char*>(back), length).c_str());
  }
}

static void test_base32_as_people_type_it() {
  uint8_t out[8];
  size_t length = 0;
  // Lower case, groups, and the "=" some tools add at the end
  TEST_ASSERT_TRUE(usercore::base32Decode("mzxw 6ytb-oi======", out, sizeof(out), &length));
  TEST_ASSERT_EQUAL(6, length);
  TEST_ASSERT_EQUAL_MEMORY("foobar", out, 6);

  const char* const bad[] = {"MZXW1", "MZXW8", "MZXW0", "MZ=XW", "MZXW6!", "MZXW6\n"};
  for (const char* text : bad) {
    TEST_ASSERT_FALSE_MESSAGE(usercore::base32Decode(text, out, sizeof(out), &length), text);
  }
  TEST_ASSERT_FALSE(usercore::base32Decode(NULL, out, sizeof(out), &length));
  // More bytes than there is room for
  TEST_ASSERT_FALSE(usercore::base32Decode("MZXW6YTBOI", out, 5, &length));
  TEST_ASSERT_TRUE(usercore::base32Decode("MZXW6YTBOI", out, 6, &length));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_sha1_known_answers);
  RUN_TEST(test_hmac_sha1_known_answers);
  RUN_TEST(test_codes_of_rfc_4226);
  RUN_TEST(test_codes_of_rfc_6238);
  RUN_TEST(test_time_steps);
  RUN_TEST(test_code_text);
  RUN_TEST(test_base32_of_rfc_4648);
  RUN_TEST(test_base32_as_people_type_it);
  return UNITY_END();
}
