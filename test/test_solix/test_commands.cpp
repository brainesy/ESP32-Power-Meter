#include <unity.h>

#include "../vectors.hpp"
#include "solix/bytes.hpp"
#include "solix/commands.hpp"

using namespace solix;

static void test_subscribe_matches_v5_plain() {
  TEST_ASSERT_EQUAL_STRING(vec::V5_SUBSCRIBE_PLAIN, toHex(subscribePayload(vec::V3_TS_VALUE)).c_str());
  TEST_ASSERT_EQUAL_HEX16(0x4100, CMD_SUBSCRIBE);
}

static void test_ac_off_matches_v7_plain() {
  TEST_ASSERT_EQUAL_STRING(vec::V7_AC_OFF_PLAIN, toHex(acOutputPayload(false, vec::V3_TS_VALUE)).c_str());
  TEST_ASSERT_EQUAL_HEX16(0x4101, CMD_AC_OUTPUT);
}

static void test_ac_on_last_payload_byte_is_01() {
  TEST_ASSERT_EQUAL_STRING("a10121a2020101fe04b61f8e6a", toHex(acOutputPayload(true, vec::V3_TS_VALUE)).c_str());
}

static void test_telemetry_cmds() {
  TEST_ASSERT_TRUE(isTelemetryCmd(0xc900));
  TEST_ASSERT_TRUE(isTelemetryCmd(0xc421));
  TEST_ASSERT_FALSE(isTelemetryCmd(0x4823));
}

void run_command_tests() {
  RUN_TEST(test_subscribe_matches_v5_plain);
  RUN_TEST(test_ac_off_matches_v7_plain);
  RUN_TEST(test_ac_on_last_payload_byte_is_01);
  RUN_TEST(test_telemetry_cmds);
}
