#include <unity.h>

#include "../vectors.hpp"
#include "solix/bytes.hpp"
#include "solix/packet.hpp"

using namespace solix;

static void test_build_matches_vector() {
  Bytes out = buildPacket(PATTERN_NEGOTIATION, 0x4829, fromHex(vec::V1_INFO_CIPHERTEXT));
  TEST_ASSERT_EQUAL_STRING(vec::V2_PACKET_4829, toHex(out).c_str());
}

static void test_split_roundtrip() {
  auto p = splitPacket(fromHex(vec::V2_PACKET_4829));
  TEST_ASSERT_TRUE(p.has_value());
  TEST_ASSERT_EQUAL_UINT8_ARRAY(PATTERN_NEGOTIATION.data(), p->pattern.data(), 3);
  TEST_ASSERT_EQUAL_HEX16(0x4829, p->cmd);
  TEST_ASSERT_EQUAL_STRING(vec::V1_INFO_CIPHERTEXT, toHex(p->payload).c_str());
}

static void test_split_rejects_bad_header() {
  Bytes b = fromHex(vec::V2_PACKET_4829);
  b[0] = 0xfe;
  TEST_ASSERT_FALSE(splitPacket(b).has_value());
}

static void test_split_rejects_length_mismatch() {
  Bytes b = fromHex(vec::V2_PACKET_4829);
  b[2] += 1;
  TEST_ASSERT_FALSE(splitPacket(b).has_value());
}

static void test_split_rejects_bad_checksum() {
  Bytes b = fromHex(vec::V2_PACKET_4829);
  b.back() ^= 0x01;
  TEST_ASSERT_FALSE(splitPacket(b).has_value());
}

static void test_split_rejects_too_short() {
  TEST_ASSERT_FALSE(splitPacket(fromHex("ff0909000300014801")).has_value());
  TEST_ASSERT_FALSE(splitPacket(Bytes{}).has_value());
}

static void test_hex_roundtrip() {
  TEST_ASSERT_EQUAL_STRING("00ff10ab", toHex(fromHex("00FF10ab")).c_str());
}

void run_packet_tests() {
  RUN_TEST(test_hex_roundtrip);
  RUN_TEST(test_build_matches_vector);
  RUN_TEST(test_split_roundtrip);
  RUN_TEST(test_split_rejects_bad_header);
  RUN_TEST(test_split_rejects_length_mismatch);
  RUN_TEST(test_split_rejects_bad_checksum);
  RUN_TEST(test_split_rejects_too_short);
}
