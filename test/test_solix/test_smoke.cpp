#include <unity.h>

void setUp() {}
void tearDown() {}

static void test_smoke_true() { TEST_ASSERT_TRUE(true); }

void run_packet_tests();
void run_tlv_tests();
void run_telemetry_tests();
void run_fragment_tests();
void run_crypto_fake_tests();
void run_session_tests();
void run_command_tests();
void run_link_fsm_tests();
void run_format_tests();
void run_ac_gesture_tests();
void run_victron_tests();
void run_level_tests();
void run_protect_tests();
void run_button_logic_tests();
void run_epoch_tests();
void run_session_tests();
void run_command_tests();
void run_link_fsm_tests();
void run_format_tests();
void run_ac_gesture_tests();
void run_button_logic_tests();
void run_epoch_tests();

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_smoke_true);
  run_packet_tests();
  run_tlv_tests();
  run_telemetry_tests();
  run_fragment_tests();
  run_crypto_fake_tests();
  run_session_tests();
  run_command_tests();
  run_link_fsm_tests();
  run_format_tests();
  run_ac_gesture_tests();
  run_victron_tests();
  run_level_tests();
  run_protect_tests();
  run_button_logic_tests();
  run_epoch_tests();
  run_session_tests();
  run_command_tests();
  run_link_fsm_tests();
  run_format_tests();
  run_ac_gesture_tests();
  run_button_logic_tests();
  run_epoch_tests();
  return UNITY_END();
}
