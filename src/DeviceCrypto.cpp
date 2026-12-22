#include "DeviceCrypto.h"

#include <esp_mac.h>
#include <esp_random.h>
#include <nvs.h>
#include <psa/crypto.h>

#include <PortalText.h>

#include "Log.h"
#include "main.h"

// The SDK's crypto library is prebuilt: make sure it has what is used here.
#if !defined(PSA_WANT_ALG_GCM) || !defined(PSA_WANT_ALG_HKDF) || !defined(PSA_WANT_ALG_PBKDF2_HMAC) || \
    !defined(PSA_WANT_ALG_SHA_256) || !defined(PSA_WANT_KEY_TYPE_AES)
#error "The SDK's crypto library was built without AES-GCM, HKDF, PBKDF2-HMAC or SHA-256"
#endif

static const uint8_t kSealVersion = 1;  // sealed data: version, nonce, ciphertext, tag
static const size_t kNonceSize = 12;
static const size_t kTagSize = 16;
static const size_t kKeySize = 32;
static const char kKeyLabel[] = "ParadoxMqtt32 v1 ";  // start of the HKDF info, before the purpose

// Where the board's secret is kept (NVS). Never rename: sealed data on the boards depends on it.
static const char kSecretNamespace[] = "bridge";
static const char kSecretKey[] = "secret";

static uint8_t boardSecret[kKeySize];
static bool works = false;
static uint32_t hashRounds = 0;

// Read the board's secret, or make it when there is none yet.
//
// A new one is made only when NVS says that there is none (first start, or the NVS partition was erased), never
// because the one that is there couldn't be read: a new secret replaces the old one for good, and with it
// everything it sealed is lost (the portal password, so the portal stays locked until the flash is erased, and
// the MQTT logins). A read that fails leaves it alone, and the next start tries again. So NVS is asked
// directly: the core's Preferences answers "nothing there" for every error.
static bool loadBoardSecret(){
  nvs_handle_t store;
  if (nvs_open(kSecretNamespace, NVS_READWRITE, &store) != ESP_OK)
  {
    return false;
  }
  size_t length = sizeof(boardSecret);
  esp_err_t read = nvs_get_blob(store, kSecretKey, boardSecret, &length);
  bool loaded = read == ESP_OK && length == sizeof(boardSecret);
  if (read == ESP_ERR_NVS_NOT_FOUND)
  {
    esp_fill_random(boardSecret, sizeof(boardSecret));
    loaded = nvs_set_blob(store, kSecretKey, boardSecret, sizeof(boardSecret)) == ESP_OK &&
             nvs_commit(store) == ESP_OK;
  }
  else if (!loaded)
  {
    // An error of the read, or a value of another length than this firmware writes
    trc("The board's secret is there but can't be used (NVS result " + String((int)read) + ", " +
        String((unsigned)length) + " bytes)");
  }
  nvs_close(store);
  if (!loaded)
  {
    portal::wipe(boardSecret, sizeof(boardSecret));
  }
  return loaded;
}

// The AES key for one purpose.
static bool deriveKey(const char* purpose, uint8_t* key){
  uint8_t mac[6];
  char info[64];
  int infoLength = snprintf(info, sizeof(info), "%s%s", kKeyLabel, purpose);
  if (infoLength <= 0 || infoLength >= (int)sizeof(info) || esp_efuse_mac_get_default(mac) != ESP_OK)
  {
    return false;
  }
  psa_key_derivation_operation_t operation = PSA_KEY_DERIVATION_OPERATION_INIT;
  bool derived =
      psa_key_derivation_setup(&operation, PSA_ALG_HKDF(PSA_ALG_SHA_256)) == PSA_SUCCESS &&
      psa_key_derivation_input_bytes(&operation, PSA_KEY_DERIVATION_INPUT_SALT, mac, sizeof(mac)) == PSA_SUCCESS &&
      psa_key_derivation_input_bytes(&operation, PSA_KEY_DERIVATION_INPUT_SECRET, boardSecret, sizeof(boardSecret)) ==
          PSA_SUCCESS &&
      psa_key_derivation_input_bytes(&operation, PSA_KEY_DERIVATION_INPUT_INFO, (const uint8_t*)info, infoLength) ==
          PSA_SUCCESS &&
      psa_key_derivation_output_bytes(&operation, key, kKeySize) == PSA_SUCCESS;
  psa_key_derivation_abort(&operation);
  return derived;
}

// The purpose's key, ready for AES-256-GCM. Destroy it after use.
static bool openKey(const char* purpose, psa_key_id_t* id){
  uint8_t key[kKeySize];
  bool opened = false;
  if (deriveKey(purpose, key))
  {
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_ENCRYPT | PSA_KEY_USAGE_DECRYPT);
    psa_set_key_algorithm(&attributes, PSA_ALG_GCM);
    psa_set_key_type(&attributes, PSA_KEY_TYPE_AES);
    psa_set_key_bits(&attributes, kKeySize * 8);
    opened = psa_import_key(&attributes, key, sizeof(key), id) == PSA_SUCCESS;
  }
  portal::wipe(key, sizeof(key));
  return opened;
}

namespace {

class BoardCrypto : public portal::Crypto {
 public:
  bool random(uint8_t* out, size_t size) override {
    esp_fill_random(out, size);
    return true;
  }

  bool passwordHash(const char* password, const uint8_t* salt, size_t saltSize, uint32_t rounds, uint8_t* out,
                    size_t outSize) override {
    psa_key_derivation_operation_t operation = PSA_KEY_DERIVATION_OPERATION_INIT;
    bool hashed =
        psa_key_derivation_setup(&operation, PSA_ALG_PBKDF2_HMAC(PSA_ALG_SHA_256)) == PSA_SUCCESS &&
        psa_key_derivation_input_integer(&operation, PSA_KEY_DERIVATION_INPUT_COST, rounds) == PSA_SUCCESS &&
        psa_key_derivation_input_bytes(&operation, PSA_KEY_DERIVATION_INPUT_SALT, salt, saltSize) == PSA_SUCCESS &&
        psa_key_derivation_input_bytes(&operation, PSA_KEY_DERIVATION_INPUT_PASSWORD, (const uint8_t*)password,
                                       strlen(password)) == PSA_SUCCESS &&
        psa_key_derivation_output_bytes(&operation, out, outSize) == PSA_SUCCESS;
    psa_key_derivation_abort(&operation);
    return hashed;
  }

  // The purpose is the key's name and is also authenticated with the data, so sealed data only opens for the
  // purpose it was sealed for.
  bool seal(const char* purpose, const uint8_t* plain, size_t plainSize, uint8_t* out, size_t outSize,
            size_t* sealedSize) override {
    psa_key_id_t key;
    if (outSize < plainSize + portal::kSealOverhead || !openKey(purpose, &key))
    {
      return false;
    }
    out[0] = kSealVersion;
    uint8_t* nonce = out + 1;
    esp_fill_random(nonce, kNonceSize);
    size_t length = 0;
    bool sealed = psa_aead_encrypt(key, PSA_ALG_GCM, nonce, kNonceSize, (const uint8_t*)purpose, strlen(purpose),
                                   plain, plainSize, nonce + kNonceSize, outSize - 1 - kNonceSize, &length) ==
                  PSA_SUCCESS;
    psa_destroy_key(key);
    *sealedSize = 1 + kNonceSize + length;
    return sealed && length == plainSize + kTagSize;
  }

  bool unseal(const char* purpose, const uint8_t* sealed, size_t sealedSize, uint8_t* out, size_t outSize,
              size_t* plainSize) override {
    psa_key_id_t key;
    if (sealedSize < portal::kSealOverhead || sealed[0] != kSealVersion || !openKey(purpose, &key))
    {
      return false;
    }
    const uint8_t* nonce = sealed + 1;
    bool opened = psa_aead_decrypt(key, PSA_ALG_GCM, nonce, kNonceSize, (const uint8_t*)purpose, strlen(purpose),
                                   nonce + kNonceSize, sealedSize - 1 - kNonceSize, out, outSize, plainSize) ==
                  PSA_SUCCESS;
    psa_destroy_key(key);
    return opened;
  }
};

BoardCrypto boardCrypto;

}  // namespace

// Known answers, so that a crypto library that is missing something or computes differently is noticed at start
// and not when a password is set.
static bool selfTest(){
  // PBKDF2-HMAC-SHA256, password "password", salt "salt", 2 rounds
  static const uint8_t kExpectedHash[32] = {0xae, 0x4d, 0x0c, 0x95, 0xaf, 0x6b, 0x46, 0xd3, 0x2d, 0x0a, 0xdf,
                                            0xf9, 0x28, 0xf0, 0x6d, 0xd0, 0x2a, 0x30, 0x3f, 0x8e, 0xf3, 0xc2,
                                            0x51, 0xdf, 0xd6, 0xe2, 0xd8, 0x5a, 0x95, 0x47, 0x4c, 0x43};
  uint8_t hash[32];
  if (!boardCrypto.passwordHash("password", (const uint8_t*)"salt", 4, 2, hash, sizeof(hash)) ||
      memcmp(hash, kExpectedHash, sizeof(hash)) != 0)
  {
    return false;
  }

  // Sealed data opens again, but not when it was changed or for another purpose
  static const uint8_t kMessage[] = "self-test message";
  uint8_t sealed[sizeof(kMessage) + portal::kSealOverhead];
  uint8_t opened[sizeof(kMessage)];
  size_t sealedSize = 0;
  size_t openedSize = 0;
  if (!boardCrypto.seal("self-test", kMessage, sizeof(kMessage), sealed, sizeof(sealed), &sealedSize) ||
      sealedSize != sizeof(sealed) || memcmp(sealed + 1 + kNonceSize, kMessage, sizeof(kMessage)) == 0 ||
      !boardCrypto.unseal("self-test", sealed, sealedSize, opened, sizeof(opened), &openedSize) ||
      openedSize != sizeof(kMessage) || memcmp(opened, kMessage, sizeof(kMessage)) != 0)
  {
    return false;
  }
  if (boardCrypto.unseal("another purpose", sealed, sealedSize, opened, sizeof(opened), &openedSize))
  {
    return false;
  }
  sealed[sealedSize - 1] ^= 0x01;
  return !boardCrypto.unseal("self-test", sealed, sealedSize, opened, sizeof(opened), &openedSize);
}

bool deviceCryptoBegin(){
  works = psa_crypto_init() == PSA_SUCCESS && loadBoardSecret() && selfTest();
  if (!works)
  {
    trc(F("Device crypto isn't available"));
  }
  return works;
}

bool deviceCryptoWorks(){
  return works;
}

portal::Crypto& deviceCrypto(){
  return boardCrypto;
}

uint32_t passwordHashRounds(){
  if (hashRounds == 0)
  {
    // Time a sample, then scale it to PasswordHashMs
    static const uint32_t kSampleRounds = 1000;
    uint8_t hash[32];
    unsigned long start = micros();
    boardCrypto.passwordHash("sample password", (const uint8_t*)"sample salt 1234", 16, kSampleRounds, hash,
                             sizeof(hash));
    unsigned long sampleMicros = micros() - start;
    if (sampleMicros == 0)
    {
      sampleMicros = 1;
    }
    uint64_t rounds = (uint64_t)kSampleRounds * PasswordHashMs * 1000 / sampleMicros;
    hashRounds = rounds < PasswordHashMinRounds   ? PasswordHashMinRounds
                 : rounds > PasswordHashMaxRounds ? PasswordHashMaxRounds
                                                  : (uint32_t)rounds;
  }
  return hashRounds;
}
