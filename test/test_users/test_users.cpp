// Tests for lib/UserCore. They run on the computer: pio test -e native
#include <ArduinoJson.h>
#include <PortalText.h>
#include <UserStore.h>
#include <UserTotp.h>
#include <string.h>
#include <string>
#include <unity.h>

void setUp() {}
void tearDown() {}

using usercore::OtpResult;
using usercore::Secret;
using usercore::Users;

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

// ---- UserStore: rights, names and keys

static void test_permission_numbers_never_change() {
  // They are in /users.json on the boards, and sealed with every user
  TEST_ASSERT_EQUAL_HEX8(0x01, usercore::kMayDisarm);
  TEST_ASSERT_EQUAL_HEX8(0x02, usercore::kMayArm);
  TEST_ASSERT_EQUAL_HEX8(0x04, usercore::kMayStay);
  TEST_ASSERT_EQUAL_HEX8(0x08, usercore::kMaySleep);
  TEST_ASSERT_EQUAL_HEX8(0x10, usercore::kMayBypass);
  TEST_ASSERT_EQUAL_HEX8(0x20, usercore::kMayStatus);
  TEST_ASSERT_EQUAL_HEX8(0x40, usercore::kMayOutputs);
  TEST_ASSERT_EQUAL_HEX8(0x80, usercore::kMaySetClock);
  TEST_ASSERT_EQUAL_STRING("panel-user", usercore::kSealPurpose);

  TEST_ASSERT_EQUAL_STRING("Disarm", usercore::permissionLabel(0));
  TEST_ASSERT_EQUAL_STRING("Arm", usercore::permissionLabel(1));
  TEST_ASSERT_EQUAL_STRING("Set the panel clock", usercore::permissionLabel(7));
  TEST_ASSERT_NULL(usercore::permissionLabel(8));
}

static void test_permission_for_each_command() {
  TEST_ASSERT_EQUAL_HEX8(usercore::kMayDisarm, usercore::permissionForCommand(paradox::kCmdDisarm));
  TEST_ASSERT_EQUAL_HEX8(usercore::kMayArm, usercore::permissionForCommand(paradox::kCmdFullArm));
  TEST_ASSERT_EQUAL_HEX8(usercore::kMayStay, usercore::permissionForCommand(paradox::kCmdStayArm));
  TEST_ASSERT_EQUAL_HEX8(usercore::kMayStay, usercore::permissionForCommand(paradox::kCmdStayArm2));
  TEST_ASSERT_EQUAL_HEX8(usercore::kMaySleep, usercore::permissionForCommand(paradox::kCmdSleepArm));
  TEST_ASSERT_EQUAL_HEX8(usercore::kMayBypass, usercore::permissionForCommand(paradox::kCmdBypass));
  TEST_ASSERT_EQUAL_HEX8(usercore::kMayStatus, usercore::permissionForCommand(paradox::kCmdPanelStatus));
  TEST_ASSERT_EQUAL_HEX8(usercore::kMayStatus, usercore::permissionForCommand(paradox::kCmdArmState));
  TEST_ASSERT_EQUAL_HEX8(usercore::kMayStatus, usercore::permissionForCommand(paradox::kCmdReadZones));
  TEST_ASSERT_EQUAL_HEX8(usercore::kMayOutputs, usercore::permissionForCommand(paradox::kCmdPgmOn));
  TEST_ASSERT_EQUAL_HEX8(usercore::kMayOutputs, usercore::permissionForCommand(paradox::kCmdPgmOff));
  TEST_ASSERT_EQUAL_HEX8(usercore::kMaySetClock, usercore::permissionForCommand(paradox::kCmdSetDate));
  // Nobody may run what isn't a command
  TEST_ASSERT_EQUAL_HEX8(0, usercore::permissionForCommand(paradox::kCmdNone));
  TEST_ASSERT_EQUAL_HEX8(0, usercore::permissionForCommand(0x77));
}

static void test_names() {
  using usercore::NameProblem;
  TEST_ASSERT_TRUE(usercore::checkName("anna") == NameProblem::None);
  TEST_ASSERT_TRUE(usercore::checkName("a") == NameProblem::None);
  TEST_ASSERT_TRUE(usercore::checkName("night-shift_2.b") == NameProblem::None);
  TEST_ASSERT_TRUE(usercore::checkName("abcdefghijklmnop") == NameProblem::None);  // 16
  TEST_ASSERT_TRUE(usercore::checkName("abcdefghijklmnopq") == NameProblem::TooLong);
  TEST_ASSERT_TRUE(usercore::checkName("") == NameProblem::Empty);
  TEST_ASSERT_TRUE(usercore::checkName(NULL) == NameProblem::Empty);
  // What would need escaping in a JSON message or isn't the same in every keyboard
  const char* const bad[] = {"Anna", "an na", "anna\"", "an\\na", "anna\n", "ann\xC3\xA1", "a{b}", "a/b", "a,b"};
  for (const char* name : bad) {
    TEST_ASSERT_TRUE_MESSAGE(usercore::checkName(name) == NameProblem::BadCharacter, name);
  }
  TEST_ASSERT_NULL(usercore::nameProblemText(NameProblem::None));
  TEST_ASSERT_NOT_NULL(usercore::nameProblemText(NameProblem::Empty));
  TEST_ASSERT_NOT_NULL(usercore::nameProblemText(NameProblem::TooLong));
  TEST_ASSERT_NOT_NULL(usercore::nameProblemText(NameProblem::BadCharacter));

  char typed[] = "Anna-B_2.X";
  usercore::lowerCase(typed);
  TEST_ASSERT_EQUAL_STRING("anna-b_2.x", typed);
}

static void test_keys() {
  using usercore::KeyProblem;
  uint8_t key[usercore::kKeyMaxBytes];
  size_t size = 0;

  // The RFC's key as an app shows it
  TEST_ASSERT_TRUE(usercore::parseKey("GEZD GNBV GY3T QOJQ GEZD GNBV GY3T QOJQ", key, &size) == KeyProblem::None);
  TEST_ASSERT_EQUAL(20, size);
  TEST_ASSERT_EQUAL_MEMORY(kRfcKey, key, 20);
  TEST_ASSERT_TRUE(usercore::parseKey("gezdgnbvgy3tqojqgezdgnbvgy3tqojq", key, &size) == KeyProblem::None);
  TEST_ASSERT_EQUAL(20, size);

  // 16 characters (80 bits) are the least, 64 (40 bytes) the most
  TEST_ASSERT_TRUE(usercore::parseKey("GEZDGNBVGY3TQOJQ", key, &size) == KeyProblem::None);
  TEST_ASSERT_EQUAL(10, size);
  TEST_ASSERT_TRUE(usercore::parseKey("GEZDGNBVGY3TQOJ", key, &size) == KeyProblem::TooShort);
  TEST_ASSERT_TRUE(usercore::parseKey("", key, &size) == KeyProblem::TooShort);
  std::string longest(64, 'A');
  TEST_ASSERT_TRUE(usercore::parseKey(longest.c_str(), key, &size) == KeyProblem::None);
  TEST_ASSERT_EQUAL(40, size);
  TEST_ASSERT_TRUE(usercore::parseKey((longest + "AA").c_str(), key, &size) == KeyProblem::TooLong);

  TEST_ASSERT_TRUE(usercore::parseKey("GEZDGNBVGY3TQOJ1", key, &size) == KeyProblem::NotBase32);
  TEST_ASSERT_TRUE(usercore::parseKey("GEZDGNBV=GY3TQOJQ", key, &size) == KeyProblem::NotBase32);
  TEST_ASSERT_NULL(usercore::keyProblemText(KeyProblem::None));
  TEST_ASSERT_NOT_NULL(usercore::keyProblemText(KeyProblem::NotBase32));
  TEST_ASSERT_NOT_NULL(usercore::keyProblemText(KeyProblem::TooShort));
  TEST_ASSERT_NOT_NULL(usercore::keyProblemText(KeyProblem::TooLong));

  // For the app: in groups of four
  char text[usercore::kNewKeyTextLength + 1];
  TEST_ASSERT_TRUE(usercore::formatKey(kRfcKey, sizeof(kRfcKey), text, sizeof(text)));
  TEST_ASSERT_EQUAL_STRING("GEZD GNBV GY3T QOJQ GEZD GNBV GY3T QOJQ", text);
  TEST_ASSERT_EQUAL(usercore::kNewKeyTextLength, strlen(text));
  TEST_ASSERT_FALSE(usercore::formatKey(kRfcKey, sizeof(kRfcKey), text, sizeof(text) - 1));  // no room
  // ...and what is shown reads back as the same key
  TEST_ASSERT_TRUE(usercore::parseKey(text, key, &size) == KeyProblem::None);
  TEST_ASSERT_EQUAL_MEMORY(kRfcKey, key, 20);
}

// ---- UserStore: the users

// Stands in for the board's crypto. Not real cryptography: just enough to tell purposes and boards apart, and
// to notice changed data.
class FakeCrypto : public portal::Crypto {
 public:
  uint8_t boardKey = 0x5A;
  uint8_t nextRandom = 1;
  bool failing = false;
  int unsealed = 0;  // how often something was opened

  bool random(uint8_t* out, size_t size) override {
    for (size_t i = 0; i < size; i++) {
      out[i] = nextRandom++;
    }
    return !failing;
  }

  bool passwordHash(const char*, const uint8_t*, size_t, uint32_t, uint8_t*, size_t) override { return false; }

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
    unsealed++;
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

// Stands in for the board's flash.
class FakeUsedSteps : public usercore::UsedSteps {
 public:
  uint32_t kept = 0;
  int writes = 0;
  bool failing = false;

  bool keep(uint32_t step) override {
    if (failing) {
      return false;
    }
    kept = step;
    writes++;
    return true;
  }
};

static const uint8_t kOtherKey[] = {0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19,
                                    0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x20, 0x21, 0x22, 0x23};

static Secret secretOf(const char* code, const uint8_t* key, size_t keySize) {
  Secret secret;
  memset(&secret, 0, sizeof(secret));
  strncpy(secret.code, code, usercore::kCodeMaxDigits);
  memcpy(secret.key, key, keySize);
  secret.keySize = static_cast<uint8_t>(keySize);
  return secret;
}

static const uint8_t kAll = 0xFF;

// anna: the RFC's key, may do everything. ben: another key, may only read the status and arm.
static void addAnnaAndBen(Users& users, FakeCrypto& crypto) {
  TEST_ASSERT_TRUE(users.add(crypto, "anna", kAll, secretOf("1234", kRfcKey, sizeof(kRfcKey))));
  TEST_ASSERT_TRUE(users.add(crypto, "ben", usercore::kMayStatus | usercore::kMayArm,
                             secretOf("567890", kOtherKey, sizeof(kOtherKey))));
}

static void test_add_find_and_open() {
  FakeCrypto crypto;
  Users users;
  TEST_ASSERT_EQUAL(0, users.count());
  TEST_ASSERT_TRUE(users.panelCodes());  // as the bridge worked before it had users
  TEST_ASSERT_EQUAL(-1, users.find("anna"));

  addAnnaAndBen(users, crypto);
  TEST_ASSERT_EQUAL(2, users.count());
  TEST_ASSERT_EQUAL(0, users.find("anna"));
  TEST_ASSERT_EQUAL(1, users.find("ben"));
  TEST_ASSERT_EQUAL(-1, users.find("Anna"));
  TEST_ASSERT_EQUAL(-1, users.find(""));
  TEST_ASSERT_EQUAL_STRING("ben", users.at(1).name);
  TEST_ASSERT_EQUAL_HEX8(usercore::kMayStatus | usercore::kMayArm, users.at(1).permissions);
  TEST_ASSERT_TRUE(users.at(0).readable);

  Secret secret;
  TEST_ASSERT_TRUE(users.open(crypto, 1, &secret));
  TEST_ASSERT_EQUAL_STRING("567890", secret.code);
  TEST_ASSERT_EQUAL(sizeof(kOtherKey), secret.keySize);
  TEST_ASSERT_EQUAL_MEMORY(kOtherKey, secret.key, sizeof(kOtherKey));
  TEST_ASSERT_FALSE(users.open(crypto, 2, &secret));  // no such user
  TEST_ASSERT_EQUAL_STRING("", secret.code);          // ...and nothing left of the one before
  TEST_ASSERT_EQUAL(0, secret.keySize);
}

static void test_sealed_record_shows_nothing() {
  FakeCrypto crypto;
  Users users;
  addAnnaAndBen(users, crypto);
  // The same length whatever the key's and the code's length, and no two alike
  TEST_ASSERT_EQUAL(96, usercore::kSealedSecretSize);
  TEST_ASSERT_TRUE(users.add(crypto, "cleo", kAll, secretOf("1234", kRfcKey, 10)));
  TEST_ASSERT_TRUE(users.add(crypto, "dora", kAll, secretOf("1234", kRfcKey, sizeof(kRfcKey))));
  TEST_ASSERT_FALSE(memcmp(users.at(0).sealed, users.at(3).sealed, usercore::kSealedSecretSize) == 0);

  JsonDocument json;
  users.toJson(json);
  std::string file;
  serializeJson(json, file);
  // Names and rights are readable, the code and the key are not in the file in any form a reader would know
  TEST_ASSERT_TRUE(file.find("\"name\":\"anna\"") != std::string::npos);
  TEST_ASSERT_TRUE(file.find("\"may\":255") != std::string::npos);
  TEST_ASSERT_TRUE(file.find("\"codes\":1") != std::string::npos);
  TEST_ASSERT_TRUE(file.find("567890") == std::string::npos);
  TEST_ASSERT_TRUE(file.find("GEZDGNBV") == std::string::npos);
  TEST_ASSERT_TRUE(file.find(hex(kOtherKey, sizeof(kOtherKey))) == std::string::npos);
  TEST_ASSERT_EQUAL(2 * usercore::kSealedSecretSize, strlen(json["users"][0]["secret"] | ""));
}

static void test_add_refuses_what_is_not_a_user() {
  FakeCrypto crypto;
  Users users;
  addAnnaAndBen(users, crypto);
  Secret good = secretOf("1234", kRfcKey, sizeof(kRfcKey));

  TEST_ASSERT_FALSE(users.add(crypto, "anna", kAll, good));  // taken
  TEST_ASSERT_FALSE(users.add(crypto, "Cleo", kAll, good));  // not a name
  TEST_ASSERT_FALSE(users.add(crypto, "", kAll, good));
  TEST_ASSERT_FALSE(users.add(crypto, "cleo", kAll, secretOf("123", kRfcKey, 20)));     // not a panel code
  TEST_ASSERT_FALSE(users.add(crypto, "cleo", kAll, secretOf("12345", kRfcKey, 20)));
  TEST_ASSERT_FALSE(users.add(crypto, "cleo", kAll, secretOf("12a4", kRfcKey, 20)));
  TEST_ASSERT_FALSE(users.add(crypto, "cleo", kAll, secretOf("1234", kRfcKey, 9)));     // key too short
  crypto.failing = true;
  TEST_ASSERT_FALSE(users.add(crypto, "cleo", kAll, good));  // nothing can be sealed
  crypto.failing = false;
  TEST_ASSERT_EQUAL(2, users.count());

  // Room for kMaxUsers
  const char* const names[] = {"u3", "u4", "u5", "u6", "u7", "u8"};
  for (const char* name : names) {
    TEST_ASSERT_TRUE(users.add(crypto, name, kAll, good));
  }
  TEST_ASSERT_EQUAL(usercore::kMaxUsers, users.count());
  TEST_ASSERT_FALSE(users.add(crypto, "u9", kAll, good));
}

static void test_change_and_remove() {
  FakeCrypto crypto;
  Users users;
  addAnnaAndBen(users, crypto);
  TEST_ASSERT_TRUE(users.add(crypto, "cleo", usercore::kMayStatus, secretOf("1111", kRfcKey, 20)));

  // New rights and a new code for ben, the key stays
  Secret secret;
  TEST_ASSERT_TRUE(users.open(crypto, 1, &secret));
  strcpy(secret.code, "4321");
  TEST_ASSERT_TRUE(users.change(crypto, 1, usercore::kMayDisarm, secret));
  TEST_ASSERT_EQUAL_HEX8(usercore::kMayDisarm, users.at(1).permissions);
  Secret again;
  TEST_ASSERT_TRUE(users.open(crypto, 1, &again));
  TEST_ASSERT_EQUAL_STRING("4321", again.code);
  TEST_ASSERT_EQUAL_MEMORY(kOtherKey, again.key, sizeof(kOtherKey));

  // A change that can't be sealed leaves the user as it was
  uint8_t before[usercore::kSealedSecretSize];
  memcpy(before, users.at(1).sealed, sizeof(before));
  crypto.failing = true;
  TEST_ASSERT_FALSE(users.change(crypto, 1, kAll, secret));
  crypto.failing = false;
  TEST_ASSERT_FALSE(users.change(crypto, 1, kAll, secretOf("12", kRfcKey, 20)));
  TEST_ASSERT_FALSE(users.change(crypto, 7, kAll, secret));
  TEST_ASSERT_EQUAL_HEX8(usercore::kMayDisarm, users.at(1).permissions);
  TEST_ASSERT_EQUAL_MEMORY(before, users.at(1).sealed, sizeof(before));

  users.remove(0);
  TEST_ASSERT_EQUAL(2, users.count());
  TEST_ASSERT_EQUAL(-1, users.find("anna"));
  TEST_ASSERT_EQUAL(0, users.find("ben"));
  TEST_ASSERT_EQUAL(1, users.find("cleo"));
  TEST_ASSERT_TRUE(users.open(crypto, 1, &again));  // the others still open
  TEST_ASSERT_EQUAL_STRING("1111", again.code);
  users.remove(5);  // no such user: nothing happens
  TEST_ASSERT_EQUAL(2, users.count());
}

// ---- UserStore: the file

static void test_file_round_trip() {
  FakeCrypto crypto;
  Users users;
  addAnnaAndBen(users, crypto);
  users.setPanelCodes(false);
  JsonDocument json;
  users.toJson(json);
  std::string file;
  serializeJson(json, file);

  JsonDocument read;
  TEST_ASSERT_FALSE(deserializeJson(read, file));
  Users loaded;
  loaded.fromJson(read, crypto);
  TEST_ASSERT_EQUAL(2, loaded.count());
  TEST_ASSERT_FALSE(loaded.panelCodes());
  TEST_ASSERT_EQUAL_STRING("anna", loaded.at(0).name);
  TEST_ASSERT_EQUAL_HEX8(usercore::kMayStatus | usercore::kMayArm, loaded.at(1).permissions);
  TEST_ASSERT_TRUE(loaded.at(0).readable);
  TEST_ASSERT_TRUE(loaded.at(1).readable);
  Secret secret;
  TEST_ASSERT_TRUE(loaded.open(crypto, 1, &secret));
  TEST_ASSERT_EQUAL_STRING("567890", secret.code);
  TEST_ASSERT_EQUAL_MEMORY(kOtherKey, secret.key, sizeof(kOtherKey));
}

static void test_file_without_users() {
  FakeCrypto crypto;
  Users users;
  addAnnaAndBen(users, crypto);
  JsonDocument empty;
  deserializeJson(empty, "{}");
  users.fromJson(empty, crypto);
  TEST_ASSERT_EQUAL(0, users.count());
  TEST_ASSERT_TRUE(users.panelCodes());  // not said: as before

  JsonDocument off;
  deserializeJson(off, "{\"codes\":0,\"users\":[]}");
  users.fromJson(off, crypto);
  TEST_ASSERT_FALSE(users.panelCodes());
}

static void test_file_from_another_board() {
  FakeCrypto crypto;
  Users users;
  addAnnaAndBen(users, crypto);
  JsonDocument json;
  users.toJson(json);

  FakeCrypto otherBoard;
  otherBoard.boardKey = 0x33;
  Users loaded;
  loaded.fromJson(json, otherBoard);
  // The users are listed, so they can be given a code and a key again, but nothing of them opens
  TEST_ASSERT_EQUAL(2, loaded.count());
  TEST_ASSERT_FALSE(loaded.at(0).readable);
  TEST_ASSERT_FALSE(loaded.at(1).readable);
  Secret secret;
  TEST_ASSERT_FALSE(loaded.open(otherBoard, 0, &secret));
  TEST_ASSERT_EQUAL_STRING("", secret.code);

  // Given a new code and key, the user is whole again
  TEST_ASSERT_TRUE(loaded.change(otherBoard, 0, kAll, secretOf("1234", kRfcKey, 20)));
  TEST_ASSERT_TRUE(loaded.at(0).readable);
  TEST_ASSERT_TRUE(loaded.open(otherBoard, 0, &secret));
}

static void test_file_that_was_changed() {
  FakeCrypto crypto;
  Users users;
  addAnnaAndBen(users, crypto);
  JsonDocument json;
  users.toJson(json);

  // More rights written into the file: the record was sealed with the rights it had, and doesn't open
  JsonDocument moreRights;
  moreRights.set(json);
  moreRights["users"][1]["may"] = 255;
  Users loaded;
  loaded.fromJson(moreRights, crypto);
  TEST_ASSERT_EQUAL(2, loaded.count());
  TEST_ASSERT_TRUE(loaded.at(0).readable);
  TEST_ASSERT_FALSE(loaded.at(1).readable);

  // Anna's record under ben's name (to use her code with his key's rights, or the other way round)
  JsonDocument swapped;
  swapped.set(json);
  std::string annasRecord = json["users"][0]["secret"] | "";
  swapped["users"][1]["secret"] = annasRecord;
  loaded.fromJson(swapped, crypto);
  TEST_ASSERT_FALSE(loaded.at(1).readable);

  // A record that is cut short, isn't hex, or is missing; rights that are no number
  JsonDocument damaged;
  deserializeJson(damaged,
                  "{\"users\":[{\"name\":\"a\",\"may\":1,\"secret\":\"0102\"},"
                  "{\"name\":\"b\",\"may\":1,\"secret\":\"zz\"},{\"name\":\"c\",\"may\":1},"
                  "{\"name\":\"d\",\"may\":\"all\",\"secret\":\"00\"},{\"name\":\"e\",\"may\":999}]}");
  loaded.fromJson(damaged, crypto);
  TEST_ASSERT_EQUAL(5, loaded.count());
  for (size_t i = 0; i < loaded.count(); i++) {
    TEST_ASSERT_FALSE(loaded.at(i).readable);
  }
  TEST_ASSERT_EQUAL_HEX8(0, loaded.at(3).permissions);
  TEST_ASSERT_EQUAL_HEX8(0, loaded.at(4).permissions);
}

static void test_file_entries_that_are_left_out() {
  FakeCrypto crypto;
  Users users;
  JsonDocument json;
  // No usable name, or a name that is there already
  deserializeJson(json,
                  "{\"users\":[{\"name\":\"Anna\",\"may\":1},{\"may\":1},{\"name\":\"\"},{\"name\":7},"
                  "{\"name\":\"ok\",\"may\":1},{\"name\":\"ok\",\"may\":2},\"text\",[1,2]]}");
  users.fromJson(json, crypto);
  TEST_ASSERT_EQUAL(1, users.count());
  TEST_ASSERT_EQUAL_STRING("ok", users.at(0).name);
  TEST_ASSERT_EQUAL_HEX8(1, users.at(0).permissions);

  // No more than there is room for
  std::string many = "{\"users\":[";
  for (int i = 0; i < 12; i++) {
    many += std::string(i > 0 ? "," : "") + "{\"name\":\"user" + std::to_string(i) + "\",\"may\":1}";
  }
  many += "]}";
  JsonDocument tooMany;
  TEST_ASSERT_FALSE(deserializeJson(tooMany, many));
  users.fromJson(tooMany, crypto);
  TEST_ASSERT_EQUAL(usercore::kMaxUsers, users.count());

  // Not a users file at all
  JsonDocument other;
  deserializeJson(other, "[1,2,3]");
  users.fromJson(other, crypto);
  TEST_ASSERT_EQUAL(0, users.count());
}

// ---- UserStore: checking a command's one-time code

static const usercore::OtpLimits kLimits = {
    1,      // one older code
    1,      // one newer code
    5,      // wrong codes...
    3600,   // ...within an hour...
    10800,  // ...lock for three hours
};

// A time in the middle of a step, so that 30 s more or less is the step next to it
static const uint64_t kNow = 1800000015ull;
static const uint8_t kArm = paradox::kCmdFullArm;

static std::string codeAt(const uint8_t* key, size_t keySize, uint64_t time) {
  return codeOfStep(key, keySize, usercore::otpStep(time));
}

static std::string annasCode(uint64_t time) {
  return codeAt(kRfcKey, sizeof(kRfcKey), time);
}

// A code that is none of anna's codes around a time
static std::string wrongCode(uint64_t time) {
  for (uint32_t number = 111111;; number++) {
    char code[usercore::kOtpDigits + 1];
    usercore::formatOtpCode(number, code);
    bool hers = false;
    for (int64_t offset = -90; offset <= 90; offset += 30) {
      hers = hers || annasCode(time + offset) == code;
    }
    if (!hers) {
      return code;
    }
  }
}

struct Bridge {
  FakeCrypto crypto;
  FakeUsedSteps used;
  Users users;

  Bridge() { addAnnaAndBen(users, crypto); }

  usercore::OtpAnswer check(const char* name, const std::string& otp, uint8_t command, uint64_t time,
                            uint32_t uptime = 1000) {
    return users.checkOtp(crypto, used, kLimits, name, otp.c_str(), command, time, uptime);
  }
};

static void test_otp_accepted() {
  Bridge bridge;
  usercore::OtpAnswer answer = bridge.check("anna", annasCode(kNow), kArm, kNow);
  TEST_ASSERT_TRUE(answer.result == OtpResult::Accepted);
  TEST_ASSERT_EQUAL(0, answer.user);
  TEST_ASSERT_EQUAL_STRING("1234", answer.code);  // the panel code the command runs with

  // ben's own key and code, in the same 30 seconds
  answer = bridge.check("ben", codeAt(kOtherKey, sizeof(kOtherKey), kNow), kArm, kNow);
  TEST_ASSERT_TRUE(answer.result == OtpResult::Accepted);
  TEST_ASSERT_EQUAL(1, answer.user);
  TEST_ASSERT_EQUAL_STRING("567890", answer.code);
}

static void test_otp_window() {
  // The code of the step before and of the step after count too, no others
  {
    Bridge bridge;
    TEST_ASSERT_TRUE(bridge.check("anna", annasCode(kNow - 30), kArm, kNow).result == OtpResult::Accepted);
  }
  {
    Bridge bridge;
    TEST_ASSERT_TRUE(bridge.check("anna", annasCode(kNow + 30), kArm, kNow).result == OtpResult::Accepted);
  }
  {
    Bridge bridge;
    TEST_ASSERT_TRUE(bridge.check("anna", annasCode(kNow - 60), kArm, kNow).result == OtpResult::Refused);
    TEST_ASSERT_TRUE(bridge.check("anna", annasCode(kNow + 60), kArm, kNow).result == OtpResult::Refused);
  }
  // With limits that take the current code only
  Bridge bridge;
  usercore::OtpLimits strict = kLimits;
  strict.stepsBack = 0;
  strict.stepsAhead = 0;
  TEST_ASSERT_TRUE(bridge.users
                       .checkOtp(bridge.crypto, bridge.used, strict, "anna", annasCode(kNow - 30).c_str(), kArm,
                                 kNow, 1000)
                       .result == OtpResult::Refused);
  TEST_ASSERT_TRUE(bridge.users
                       .checkOtp(bridge.crypto, bridge.used, strict, "anna", annasCode(kNow).c_str(), kArm, kNow,
                                 1000)
                       .result == OtpResult::Accepted);
}

static void test_otp_works_once() {
  Bridge bridge;
  std::string code = annasCode(kNow);
  TEST_ASSERT_TRUE(bridge.check("anna", code, kArm, kNow).result == OtpResult::Accepted);
  // The same code again: for the same command, for another one, a few seconds later
  usercore::OtpAnswer again = bridge.check("anna", code, kArm, kNow);
  TEST_ASSERT_TRUE(again.result == OtpResult::Used);
  TEST_ASSERT_EQUAL_STRING("", again.code);
  TEST_ASSERT_TRUE(bridge.check("anna", code, paradox::kCmdDisarm, kNow + 10).result == OtpResult::Used);
  TEST_ASSERT_TRUE(bridge.check("anna", code, kArm, kNow + 30).result == OtpResult::Used);  // as "the one before"
  // An older code that was never sent is used up with it
  TEST_ASSERT_TRUE(bridge.check("anna", annasCode(kNow - 30), kArm, kNow).result == OtpResult::Used);
  // A used code doesn't count as a wrong one: sending twice locks nobody
  for (int i = 0; i < 10; i++) {
    TEST_ASSERT_TRUE(bridge.check("anna", code, kArm, kNow).result == OtpResult::Used);
  }
  // The next code works
  TEST_ASSERT_TRUE(bridge.check("anna", annasCode(kNow + 30), kArm, kNow + 30).result == OtpResult::Accepted);
}

static void test_otp_of_a_clock_that_is_ahead_works_once() {
  Bridge bridge;
  // The app is a step ahead: its code is accepted, and the same code isn't when the bridge gets there
  std::string ahead = annasCode(kNow + 30);
  TEST_ASSERT_TRUE(bridge.check("anna", ahead, kArm, kNow).result == OtpResult::Accepted);
  TEST_ASSERT_TRUE(bridge.check("anna", ahead, kArm, kNow + 30).result == OtpResult::Used);
  TEST_ASSERT_TRUE(bridge.check("anna", annasCode(kNow), kArm, kNow).result == OtpResult::Used);
}

static void test_otp_refused() {
  Bridge bridge;
  // Nobody of that name, a wrong code, and what isn't a code: one answer
  usercore::OtpAnswer answer = bridge.check("carl", annasCode(kNow), kArm, kNow);
  TEST_ASSERT_TRUE(answer.result == OtpResult::Refused);
  TEST_ASSERT_EQUAL(-1, answer.user);
  TEST_ASSERT_EQUAL_STRING("", answer.code);
  TEST_ASSERT_TRUE(bridge.check("", annasCode(kNow), kArm, kNow).result == OtpResult::Refused);
  TEST_ASSERT_TRUE(bridge.check("anna", wrongCode(kNow), kArm, kNow).result == OtpResult::Refused);
  TEST_ASSERT_TRUE(bridge.check("anna", "", kArm, kNow).result == OtpResult::Refused);
  TEST_ASSERT_TRUE(bridge.check("anna", annasCode(kNow) + "0", kArm, kNow).result == OtpResult::Refused);
  // Another user's code
  TEST_ASSERT_TRUE(bridge.check("anna", codeAt(kOtherKey, sizeof(kOtherKey), kNow), kArm, kNow).result ==
                   OtpResult::Refused);
  TEST_ASSERT_TRUE(bridge.users
                       .checkOtp(bridge.crypto, bridge.used, kLimits, NULL, annasCode(kNow).c_str(), kArm, kNow, 0)
                       .result == OtpResult::Refused);
  // None of it used the code up
  TEST_ASSERT_TRUE(bridge.check("anna", annasCode(kNow), kArm, kNow).result == OtpResult::Accepted);
}

static void test_otp_rights() {
  Bridge bridge;
  // ben may arm and read the status, nothing else
  auto bensCode = [](uint64_t time) { return codeAt(kOtherKey, sizeof(kOtherKey), time); };
  usercore::OtpAnswer answer = bridge.check("ben", bensCode(kNow), paradox::kCmdDisarm, kNow);
  TEST_ASSERT_TRUE(answer.result == OtpResult::NotAllowed);
  TEST_ASSERT_EQUAL(1, answer.user);
  TEST_ASSERT_EQUAL_STRING("", answer.code);  // no panel code leaves the store for it
  // The code is used up all the same: whoever saw it can't send it again with a command that is allowed
  TEST_ASSERT_TRUE(bridge.check("ben", bensCode(kNow), kArm, kNow).result == OtpResult::Used);

  uint64_t time = kNow;
  const uint8_t allowed[] = {paradox::kCmdFullArm, paradox::kCmdPanelStatus, paradox::kCmdArmState,
                             paradox::kCmdReadZones};
  for (uint8_t command : allowed) {
    time += 30;
    TEST_ASSERT_TRUE(bridge.check("ben", bensCode(time), command, time).result == OtpResult::Accepted);
  }
  const uint8_t forbidden[] = {paradox::kCmdDisarm,  paradox::kCmdStayArm, paradox::kCmdSleepArm,
                               paradox::kCmdBypass,  paradox::kCmdPgmOn,   paradox::kCmdPgmOff,
                               paradox::kCmdSetDate, paradox::kCmdNone,    0x77};
  for (uint8_t command : forbidden) {
    time += 30;
    TEST_ASSERT_TRUE(bridge.check("ben", bensCode(time), command, time).result == OtpResult::NotAllowed);
  }
}

static void test_otp_lock_after_wrong_codes() {
  Bridge bridge;
  std::string wrong = wrongCode(kNow);
  for (int i = 0; i < 4; i++) {
    TEST_ASSERT_TRUE(bridge.check("anna", wrong, kArm, kNow, 1000 + i).result == OtpResult::Refused);
    TEST_ASSERT_EQUAL(0, bridge.users.lockSecondsLeft(0, 1000 + i));
  }
  // The fifth locks her
  usercore::OtpAnswer answer = bridge.check("anna", wrong, kArm, kNow, 1004);
  TEST_ASSERT_TRUE(answer.result == OtpResult::LockedNow);
  TEST_ASSERT_EQUAL(10800, answer.lockSeconds);
  TEST_ASSERT_TRUE(bridge.users.at(0).locked);
  TEST_ASSERT_EQUAL(10800, bridge.users.lockSecondsLeft(0, 1004));

  // Locked: also the right code is refused, and nothing is opened or computed for it
  int unsealedBefore = bridge.crypto.unsealed;
  answer = bridge.check("anna", annasCode(kNow), kArm, kNow, 1604);
  TEST_ASSERT_TRUE(answer.result == OtpResult::Locked);
  TEST_ASSERT_EQUAL(10200, answer.lockSeconds);
  TEST_ASSERT_EQUAL_STRING("", answer.code);
  TEST_ASSERT_EQUAL(unsealedBefore, bridge.crypto.unsealed);
  // ...and the code wasn't used up by that, nor did more wrong codes make the lock longer
  TEST_ASSERT_TRUE(bridge.check("anna", wrong, kArm, kNow, 5000).result == OtpResult::Locked);
  TEST_ASSERT_EQUAL(1, bridge.users.lockSecondsLeft(0, 1004 + 10799));
  // ben isn't locked with her
  TEST_ASSERT_TRUE(bridge.check("ben", codeAt(kOtherKey, sizeof(kOtherKey), kNow), kArm, kNow, 1604).result ==
                   OtpResult::Accepted);

  // Three hours later she is back, with a clean count
  TEST_ASSERT_EQUAL(0, bridge.users.lockSecondsLeft(0, 1004 + 10800));
  uint64_t later = kNow + 10800;
  TEST_ASSERT_TRUE(bridge.check("anna", annasCode(later), kArm, later, 1004 + 10800).result ==
                   OtpResult::Accepted);
  TEST_ASSERT_FALSE(bridge.users.at(0).locked);
  for (int i = 0; i < 4; i++) {
    TEST_ASSERT_TRUE(bridge.check("anna", wrong, kArm, later, 12000 + i).result == OtpResult::Refused);
  }
}

static void test_otp_lock_counts_in_bridge_time() {
  Bridge bridge;
  std::string wrong = wrongCode(kNow);
  for (int i = 0; i < 5; i++) {
    bridge.check("anna", wrong, kArm, kNow, 1000);
  }
  // The clock set a day ahead doesn't end the lock: it runs on the time since the bridge started
  uint64_t tomorrow = kNow + 86400;
  TEST_ASSERT_TRUE(bridge.check("anna", annasCode(tomorrow), kArm, tomorrow, 1060).result == OtpResult::Locked);
}

static void test_otp_wrong_codes_are_forgotten() {
  Bridge bridge;
  std::string wrong = wrongCode(kNow);
  // Four wrong codes, then a right one: the count starts again
  for (int i = 0; i < 4; i++) {
    TEST_ASSERT_TRUE(bridge.check("anna", wrong, kArm, kNow, 1000).result == OtpResult::Refused);
  }
  TEST_ASSERT_TRUE(bridge.check("anna", annasCode(kNow), kArm, kNow, 1000).result == OtpResult::Accepted);
  for (int i = 0; i < 4; i++) {
    TEST_ASSERT_TRUE(bridge.check("anna", wrong, kArm, kNow, 1001).result == OtpResult::Refused);
  }
  // More than an hour after the first of them, they are forgotten too: four more don't lock
  for (int i = 0; i < 4; i++) {
    TEST_ASSERT_TRUE(bridge.check("anna", wrong, kArm, kNow, 1001 + 3601).result == OtpResult::Refused);
  }
  TEST_ASSERT_FALSE(bridge.users.at(0).locked);
  // ...but the fifth within the hour does
  TEST_ASSERT_TRUE(bridge.check("anna", wrong, kArm, kNow, 1001 + 3601 + 3600).result == OtpResult::LockedNow);
}

static void test_otp_unlock() {
  Bridge bridge;
  std::string wrong = wrongCode(kNow);
  for (int i = 0; i < 5; i++) {
    bridge.check("anna", wrong, kArm, kNow, 1000);
  }
  TEST_ASSERT_TRUE(bridge.users.at(0).locked);
  bridge.users.unlock(0);
  TEST_ASSERT_EQUAL(0, bridge.users.lockSecondsLeft(0, 1000));
  TEST_ASSERT_TRUE(bridge.check("anna", annasCode(kNow), kArm, kNow, 1001).result == OtpResult::Accepted);
  bridge.users.unlock(9);  // no such user: nothing happens
}

static void test_otp_used_steps_are_kept() {
  Bridge bridge;
  TEST_ASSERT_TRUE(bridge.check("anna", annasCode(kNow), kArm, kNow).result == OtpResult::Accepted);
  TEST_ASSERT_EQUAL_UINT32(usercore::otpStep(kNow), bridge.used.kept);
  TEST_ASSERT_EQUAL(1, bridge.used.writes);
  // ben in the same step: nothing newer to keep, so nothing is written
  TEST_ASSERT_TRUE(bridge.check("ben", codeAt(kOtherKey, sizeof(kOtherKey), kNow), kArm, kNow).result ==
                   OtpResult::Accepted);
  TEST_ASSERT_EQUAL(1, bridge.used.writes);
  // Wrong and used codes write nothing either
  bridge.check("anna", annasCode(kNow), kArm, kNow);
  bridge.check("anna", wrongCode(kNow), kArm, kNow);
  bridge.check("carl", annasCode(kNow), kArm, kNow);
  TEST_ASSERT_EQUAL(1, bridge.used.writes);
  TEST_ASSERT_TRUE(bridge.check("anna", annasCode(kNow + 30), kArm, kNow + 30).result == OtpResult::Accepted);
  TEST_ASSERT_EQUAL(2, bridge.used.writes);
  TEST_ASSERT_EQUAL_UINT32(usercore::otpStep(kNow + 30), bridge.used.kept);
}

static void test_otp_not_accepted_when_it_cannot_be_kept() {
  Bridge bridge;
  bridge.used.failing = true;
  usercore::OtpAnswer answer = bridge.check("anna", annasCode(kNow), kArm, kNow);
  TEST_ASSERT_TRUE(answer.result == OtpResult::NotKept);
  TEST_ASSERT_EQUAL_STRING("", answer.code);
  // Nothing happened: it isn't used up and didn't count as wrong
  TEST_ASSERT_EQUAL(0, bridge.users.at(0).failures);
  bridge.used.failing = false;
  TEST_ASSERT_TRUE(bridge.check("anna", annasCode(kNow), kArm, kNow).result == OtpResult::Accepted);
}

static void test_otp_used_codes_stay_used_after_a_restart() {
  Bridge before;
  std::string code = annasCode(kNow);
  TEST_ASSERT_TRUE(before.check("anna", code, kArm, kNow).result == OtpResult::Accepted);
  JsonDocument file;
  before.users.toJson(file);

  // The bridge starts again: the users from the file, the newest used step from the flash
  FakeCrypto crypto;
  FakeUsedSteps used;
  Users after;
  after.fromJson(file, crypto);
  after.setUsedStep(before.used.kept);
  // The code from before the restart is still used up, for anna and for everyone else...
  TEST_ASSERT_TRUE(after.checkOtp(crypto, used, kLimits, "anna", code.c_str(), kArm, kNow + 5, 10).result ==
                   OtpResult::Used);
  // ...also when the clock was set back to make an older one current again
  uint64_t setBack = kNow - 600;
  TEST_ASSERT_TRUE(after.checkOtp(crypto, used, kLimits, "anna", annasCode(setBack).c_str(), kArm, setBack, 20)
                       .result == OtpResult::Used);
  TEST_ASSERT_EQUAL(0, used.writes);
  // The next code works
  TEST_ASSERT_TRUE(after.checkOtp(crypto, used, kLimits, "anna", annasCode(kNow + 30).c_str(), kArm, kNow + 30,
                                  30)
                       .result == OtpResult::Accepted);
}

static void test_otp_of_a_clock_that_was_set_back() {
  Bridge bridge;
  auto bensCode = [](uint64_t time) { return codeAt(kOtherKey, sizeof(kOtherKey), time); };
  TEST_ASSERT_TRUE(bridge.check("anna", annasCode(kNow), kArm, kNow).result == OtpResult::Accepted);
  // ben hasn't sent anything yet. Someone kept a code of his from ten minutes ago that never reached the
  // bridge, and sets the bridge's clock back to that time: the code is right for that time, but that time
  // is over, as anna's code has shown.
  uint64_t before = kNow - 600;
  TEST_ASSERT_TRUE(bridge.check("ben", bensCode(before), kArm, before).result == OtpResult::Used);
  // What the window allows still works for him: the step before the newest accepted one...
  TEST_ASSERT_TRUE(bridge.check("ben", bensCode(kNow - 30), kArm, kNow).result == OtpResult::Accepted);
  // ...and for a third user two steps before it (the newest may have been a step ahead, this one a step behind)
  TEST_ASSERT_TRUE(bridge.users.add(bridge.crypto, "cleo", kAll, secretOf("1111", kOtherKey, 10)));
  // (added after anna's code was accepted: that step is used up for her, see test_otp_of_a_user_added_again)
  TEST_ASSERT_TRUE(bridge.check("cleo", codeAt(kOtherKey, 10, kNow), kArm, kNow).result == OtpResult::Used);
  TEST_ASSERT_TRUE(bridge.check("cleo", codeAt(kOtherKey, 10, kNow + 30), kArm, kNow + 30).result ==
                   OtpResult::Accepted);
}

static void test_otp_of_a_user_added_again() {
  Bridge bridge;
  std::string code = annasCode(kNow);
  TEST_ASSERT_TRUE(bridge.check("anna", code, kArm, kNow).result == OtpResult::Accepted);
  // Removed and added again with the same key: the code from before isn't new for her
  bridge.users.remove(0);
  TEST_ASSERT_TRUE(bridge.users.add(bridge.crypto, "anna", kAll, secretOf("1234", kRfcKey, sizeof(kRfcKey))));
  TEST_ASSERT_TRUE(bridge.check("anna", code, kArm, kNow).result == OtpResult::Used);
  TEST_ASSERT_TRUE(bridge.check("anna", annasCode(kNow + 30), kArm, kNow + 30).result == OtpResult::Accepted);
}

static void test_otp_of_a_user_added_when_the_users_were_gone() {
  // The bridge starts without users (their file is gone, or can't be read), but its flash still knows the
  // newest step a code was accepted for. The step is set before any user exists.
  FakeCrypto crypto;
  FakeUsedSteps used;
  Users users;
  uint32_t kept = usercore::otpStep(kNow);
  used.kept = kept;
  users.setUsedStep(kept);
  // anna is added again, with the key she had
  TEST_ASSERT_TRUE(users.add(crypto, "anna", kAll, secretOf("1234", kRfcKey, sizeof(kRfcKey))));
  // Her codes up to that step stay used, also with the clock set back to their time
  TEST_ASSERT_TRUE(users.checkOtp(crypto, used, kLimits, "anna", annasCode(kNow).c_str(), kArm, kNow, 10).result ==
                   OtpResult::Used);
  uint64_t before = kNow - 3600;
  TEST_ASSERT_TRUE(users.checkOtp(crypto, used, kLimits, "anna", annasCode(before).c_str(), kArm, before, 20)
                       .result == OtpResult::Used);
  // ...and the newer step in the flash wasn't replaced by an older one
  TEST_ASSERT_EQUAL(0, used.writes);
  TEST_ASSERT_EQUAL_UINT32(kept, used.kept);
  TEST_ASSERT_TRUE(users.checkOtp(crypto, used, kLimits, "anna", annasCode(kNow + 30).c_str(), kArm, kNow + 30, 30)
                       .result == OtpResult::Accepted);

  // The same when the users come from a file after the step was set
  JsonDocument file;
  users.toJson(file);
  Users again;
  again.setUsedStep(usercore::otpStep(kNow + 30));
  again.fromJson(file, crypto);
  TEST_ASSERT_TRUE(again.checkOtp(crypto, used, kLimits, "anna", annasCode(kNow + 30).c_str(), kArm, kNow + 30, 40)
                       .result == OtpResult::Used);
}

static void test_otp_of_an_unreadable_user() {
  Bridge bridge;
  JsonDocument file;
  bridge.users.toJson(file);
  FakeCrypto otherBoard;
  otherBoard.boardKey = 0x33;
  Users users;
  users.fromJson(file, otherBoard);
  usercore::OtpAnswer answer =
      users.checkOtp(otherBoard, bridge.used, kLimits, "anna", annasCode(kNow).c_str(), kArm, kNow, 10);
  TEST_ASSERT_TRUE(answer.result == OtpResult::Unreadable);
  TEST_ASSERT_EQUAL(0, answer.user);
  TEST_ASSERT_EQUAL_STRING("", answer.code);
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
  RUN_TEST(test_permission_numbers_never_change);
  RUN_TEST(test_permission_for_each_command);
  RUN_TEST(test_names);
  RUN_TEST(test_keys);
  RUN_TEST(test_add_find_and_open);
  RUN_TEST(test_sealed_record_shows_nothing);
  RUN_TEST(test_add_refuses_what_is_not_a_user);
  RUN_TEST(test_change_and_remove);
  RUN_TEST(test_file_round_trip);
  RUN_TEST(test_file_without_users);
  RUN_TEST(test_file_from_another_board);
  RUN_TEST(test_file_that_was_changed);
  RUN_TEST(test_file_entries_that_are_left_out);
  RUN_TEST(test_otp_accepted);
  RUN_TEST(test_otp_window);
  RUN_TEST(test_otp_works_once);
  RUN_TEST(test_otp_of_a_clock_that_is_ahead_works_once);
  RUN_TEST(test_otp_refused);
  RUN_TEST(test_otp_rights);
  RUN_TEST(test_otp_lock_after_wrong_codes);
  RUN_TEST(test_otp_lock_counts_in_bridge_time);
  RUN_TEST(test_otp_wrong_codes_are_forgotten);
  RUN_TEST(test_otp_unlock);
  RUN_TEST(test_otp_used_steps_are_kept);
  RUN_TEST(test_otp_not_accepted_when_it_cannot_be_kept);
  RUN_TEST(test_otp_used_codes_stay_used_after_a_restart);
  RUN_TEST(test_otp_of_a_clock_that_was_set_back);
  RUN_TEST(test_otp_of_a_user_added_again);
  RUN_TEST(test_otp_of_a_user_added_when_the_users_were_gone);
  RUN_TEST(test_otp_of_an_unreadable_user);
  return UNITY_END();
}
