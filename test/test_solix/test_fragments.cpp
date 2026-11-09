#include <unity.h>

#include "solix/bytes.hpp"
#include "solix/fragments.hpp"

using namespace solix;

static void test_single_passthrough() {
  Reassembler r;
  auto out = r.push(0xc421, fromHex("11aabbcc"));
  TEST_ASSERT_TRUE(out.has_value());
  TEST_ASSERT_EQUAL_STRING("aabbcc", toHex(*out).c_str());
}

static void test_zero_total_passthrough() {
  Reassembler r;
  auto out = r.push(0xc421, fromHex("00aabb"));
  TEST_ASSERT_TRUE(out.has_value());
  TEST_ASSERT_EQUAL_STRING("aabb", toHex(*out).c_str());
}

static void test_two_fragments_in_order() {
  Reassembler r;
  TEST_ASSERT_FALSE(r.push(0xc421, fromHex("12aaaa")).has_value());
  auto out = r.push(0xc421, fromHex("22bbbb"));
  TEST_ASSERT_TRUE(out.has_value());
  TEST_ASSERT_EQUAL_STRING("aaaabbbb", toHex(*out).c_str());
}

static void test_two_fragments_out_of_order() {
  Reassembler r;
  TEST_ASSERT_FALSE(r.push(0xc421, fromHex("22bbbb")).has_value());
  auto out = r.push(0xc421, fromHex("12aaaa"));
  TEST_ASSERT_TRUE(out.has_value());
  TEST_ASSERT_EQUAL_STRING("aaaabbbb", toHex(*out).c_str());
}

static void test_restart_on_index_one() {
  Reassembler r;
  TEST_ASSERT_FALSE(r.push(0xc421, fromHex("12aaaa")).has_value());
  TEST_ASSERT_FALSE(r.push(0xc421, fromHex("12cccc")).has_value());
  auto out = r.push(0xc421, fromHex("22bbbb"));
  TEST_ASSERT_TRUE(out.has_value());
  TEST_ASSERT_EQUAL_STRING("ccccbbbb", toHex(*out).c_str());
}

static void test_total_change_restarts() {
  Reassembler r;
  TEST_ASSERT_FALSE(r.push(0xc421, fromHex("13aaaa")).has_value());
  TEST_ASSERT_FALSE(r.push(0xc421, fromHex("22bbbb")).has_value());  // total now 2, index 2 only
  auto out = r.push(0xc421, fromHex("12cccc"));
  TEST_ASSERT_TRUE(out.has_value());
  TEST_ASSERT_EQUAL_STRING("ccccbbbb", toHex(*out).c_str());
}

static void test_separate_cmds_do_not_mix() {
  Reassembler r;
  TEST_ASSERT_FALSE(r.push(0xc900, fromHex("12aaaa")).has_value());
  TEST_ASSERT_FALSE(r.push(0xc421, fromHex("12cccc")).has_value());
  auto a = r.push(0xc900, fromHex("22bbbb"));
  TEST_ASSERT_EQUAL_STRING("aaaabbbb", toHex(*a).c_str());
  auto b = r.push(0xc421, fromHex("22dddd"));
  TEST_ASSERT_EQUAL_STRING("ccccdddd", toHex(*b).c_str());
}

static void test_empty_payload_is_nullopt() {
  Reassembler r;
  TEST_ASSERT_FALSE(r.push(0xc421, Bytes{}).has_value());
}

static void test_buffer_cleared_after_completion() {
  Reassembler r;
  r.push(0xc421, fromHex("12aaaa"));
  r.push(0xc421, fromHex("22bbbb"));
  TEST_ASSERT_FALSE(r.push(0xc421, fromHex("22eeee")).has_value());
}

void run_fragment_tests() {
  RUN_TEST(test_single_passthrough);
  RUN_TEST(test_zero_total_passthrough);
  RUN_TEST(test_two_fragments_in_order);
  RUN_TEST(test_two_fragments_out_of_order);
  RUN_TEST(test_restart_on_index_one);
  RUN_TEST(test_total_change_restarts);
  RUN_TEST(test_separate_cmds_do_not_mix);
  RUN_TEST(test_empty_payload_is_nullopt);
  RUN_TEST(test_buffer_cleared_after_completion);
}
