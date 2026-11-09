#include <unity.h>

#include "../vectors.hpp"
#include "solix/bytes.hpp"
#include "solix/tlv.hpp"

using namespace solix;

static void test_parse_real_telemetry_keys() {
  Bytes raw = fromHex(vec::V8_TELEMETRY_PLAIN);
  TlvMap m = parseTlv(raw.data(), raw.size());
  for (uint8_t id : {0xa1, 0xa2, 0xa5, 0xa6, 0xa7, 0xa8, 0xaa, 0xd9, 0xf0, 0xfe}) {
    TEST_ASSERT_TRUE_MESSAGE(m.count(id) == 1, "missing id");
  }
  TEST_ASSERT_EQUAL_STRING("041a00646400", toHex(m.at(0xa5)).c_str());
}

static void test_leading_zero_stripped() {
  Bytes raw = fromHex("00a10131");
  TlvMap m = parseTlv(raw.data(), raw.size());
  TEST_ASSERT_EQUAL(1, m.size());
  TEST_ASSERT_EQUAL_STRING("31", toHex(m.at(0xa1)).c_str());
}

static void test_truncated_entry_returns_partial() {
  Bytes raw = fromHex("a10105a20501");
  TlvMap m = parseTlv(raw.data(), raw.size());
  TEST_ASSERT_EQUAL(1, m.size());
  TEST_ASSERT_EQUAL_STRING("05", toHex(m.at(0xa1)).c_str());
}

static void test_id_without_length_is_empty() {
  Bytes raw = fromHex("a10105a2");
  TlvMap m = parseTlv(raw.data(), raw.size());
  TEST_ASSERT_EQUAL(2, m.size());
  TEST_ASSERT_TRUE(m.at(0xa2).empty());
}

static void test_uint_le_slice() {
  TlvMap m{{0xa6, fromHex("043d000000000013016401000000")}};
  auto v = tlvUintLE(m, 0xa6, 7, 9);
  TEST_ASSERT_TRUE(v.has_value());
  TEST_ASSERT_EQUAL_UINT32(275, *v);
  auto whole = tlvUintLE(m, 0xa6, 1, 3);  // 3d 00
  TEST_ASSERT_EQUAL_UINT32(61, *whole);
}

static void test_uint_le_open_end() {
  TlvMap m{{0xa8, fromHex("04000000")}};
  auto v = tlvUintLE(m, 0xa8, 2, 0);  // bytes [2:] = 00 00
  TEST_ASSERT_TRUE(v.has_value());
  TEST_ASSERT_EQUAL_UINT32(0, *v);
}

static void test_int_le_signed() {
  TlvMap m{{0xa5, fromHex("04f600646400")}};
  auto v = tlvIntLE(m, 0xa5, 1, 2);
  TEST_ASSERT_TRUE(v.has_value());
  TEST_ASSERT_EQUAL_INT32(-10, *v);
}

static void test_absent_id_is_nullopt() {
  TlvMap m{{0xa1, fromHex("31")}};
  TEST_ASSERT_FALSE(tlvUintLE(m, 0xa5, 3, 4).has_value());
  TEST_ASSERT_FALSE(tlvAscii(m, 0xa2, 3, 20).has_value());
}

static void test_out_of_range_slice_is_nullopt() {
  TlvMap m{{0xa5, fromHex("041a00")}};
  TEST_ASSERT_FALSE(tlvUintLE(m, 0xa5, 3, 4).has_value());
  TEST_ASSERT_FALSE(tlvUintLE(m, 0xa5, 2, 1).has_value());
}

static void test_ascii_slice() {
  Bytes raw = fromHex(vec::V8_TELEMETRY_PLAIN);
  TlvMap m = parseTlv(raw.data(), raw.size());
  auto s = tlvAscii(m, 0xa2, 3, 20);
  TEST_ASSERT_TRUE(s.has_value());
  TEST_ASSERT_EQUAL_STRING("APCDPTC0G27400469", s->c_str());
}

void run_tlv_tests() {
  RUN_TEST(test_parse_real_telemetry_keys);
  RUN_TEST(test_leading_zero_stripped);
  RUN_TEST(test_truncated_entry_returns_partial);
  RUN_TEST(test_id_without_length_is_empty);
  RUN_TEST(test_uint_le_slice);
  RUN_TEST(test_uint_le_open_end);
  RUN_TEST(test_int_le_signed);
  RUN_TEST(test_absent_id_is_nullopt);
  RUN_TEST(test_out_of_range_slice_is_nullopt);
  RUN_TEST(test_ascii_slice);
}
