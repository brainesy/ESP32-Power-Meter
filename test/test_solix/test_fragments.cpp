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

static void test_lost_first_fragment_recovers_on_next_sequence() {
  // Stream A1 A2 B1 B2 with A1 lost: A2 must not be glued onto B1.
  Reassembler r;
  TEST_ASSERT_FALSE(r.push(0xc421, fromHex("22aaaa")).has_value());  // A2 (A1 lost)
  TEST_ASSERT_FALSE(r.push(0xc421, fromHex("12bbbb")).has_value());  // B1 restarts
  auto out = r.push(0xc421, fromHex("22cccc"));                        // B2
  TEST_ASSERT_TRUE(out.has_value());
  TEST_ASSERT_EQUAL_STRING("bbbbcccc", toHex(*out).c_str());
}

static void test_duplicate_index_restarts() {
  Reassembler r;
  TEST_ASSERT_FALSE(r.push(0xc421, fromHex("13aaaa")).has_value());
  TEST_ASSERT_FALSE(r.push(0xc421, fromHex("23bbbb")).has_value());
  TEST_ASSERT_FALSE(r.push(0xc421, fromHex("23cccc")).has_value());  // index 2 again: stale sequence
  TEST_ASSERT_FALSE(r.push(0xc421, fromHex("33dddd")).has_value());  // only 2 and 3 held now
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
  TEST_ASSERT_FALSE(r.push(0xc421, fromHex("22bbbb")).has_value());  // total changed: old sequence dropped
  TEST_ASSERT_FALSE(r.push(0xc421, fromHex("12cccc")).has_value());  // index 1: new sequence
  auto out = r.push(0xc421, fromHex("22dddd"));
  TEST_ASSERT_TRUE(out.has_value());
  TEST_ASSERT_EQUAL_STRING("ccccdddd", toHex(*out).c_str());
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
  RUN_TEST(test_lost_first_fragment_recovers_on_next_sequence);
  RUN_TEST(test_duplicate_index_restarts);
  RUN_TEST(test_restart_on_index_one);
  RUN_TEST(test_total_change_restarts);
  RUN_TEST(test_separate_cmds_do_not_mix);
  RUN_TEST(test_empty_payload_is_nullopt);
  RUN_TEST(test_buffer_cleared_after_completion);
}
