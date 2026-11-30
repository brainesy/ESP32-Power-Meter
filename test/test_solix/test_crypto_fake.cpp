#include <unity.h>

#include "solix/bytes.hpp"
#include "solix/crypto.hpp"
#include "solix/crypto_fake.hpp"

using namespace solix;

static void test_fake_roundtrip() {
  FakeCrypto c;
  Bytes pt = fromHex("a104b61f8e6a"), ct, back;
  TEST_ASSERT_TRUE(c.gcmSeal(NEGOTIATION_KEY, NEGOTIATION_NONCE, pt, ct));
  TEST_ASSERT_EQUAL(pt.size() + 16, ct.size());
  TEST_ASSERT_EQUAL_STRING("a104b61f8e6aeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee", toHex(ct).c_str());
  TEST_ASSERT_TRUE(c.gcmOpen(NEGOTIATION_KEY, NEGOTIATION_NONCE, ct, back));
  TEST_ASSERT_EQUAL_STRING("a104b61f8e6a", toHex(back).c_str());
}

static void test_fake_rejects_bad_tag() {
  FakeCrypto c;
  Bytes ct = fromHex("a104b61f8e6aeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeed"), back;
  TEST_ASSERT_FALSE(c.gcmOpen(NEGOTIATION_KEY, NEGOTIATION_NONCE, ct, back));
  Bytes tooShort = fromHex("eeee");
  TEST_ASSERT_FALSE(c.gcmOpen(NEGOTIATION_KEY, NEGOTIATION_NONCE, tooShort, back));
}

static void test_fake_ecdh_fixed_values() {
  FakeCrypto c;
  std::array<uint8_t, 64> pub{};
  std::array<uint8_t, 32> secret{};
  TEST_ASSERT_TRUE(c.ecdhGenerate(pub));
  TEST_ASSERT_EQUAL_HEX8(0x11, pub[0]);
  TEST_ASSERT_EQUAL_HEX8(0x11, pub[63]);
  TEST_ASSERT_TRUE(c.ecdhShared(pub, secret));
  TEST_ASSERT_EQUAL_HEX8(0x22, secret[0]);
  TEST_ASSERT_EQUAL_HEX8(0x22, secret[31]);
}

static void test_constants_match_reference() {
  TEST_ASSERT_EQUAL_STRING("b8ff7422955d4eb6d554a2c470280559", toHex(NEGOTIATION_KEY, 16).c_str());
  TEST_ASSERT_EQUAL_STRING("6ba3e3f2f3a60f2971ce5d1f", toHex(NEGOTIATION_NONCE, 12).c_str());
  TEST_ASSERT_EQUAL_STRING("3322110077665544bbaa9988ffeeddcc", toHex(AAD, 16).c_str());
}

void run_crypto_fake_tests() {
  RUN_TEST(test_fake_roundtrip);
  RUN_TEST(test_fake_rejects_bad_tag);
  RUN_TEST(test_fake_ecdh_fixed_values);
  RUN_TEST(test_constants_match_reference);
}
