#include <unity.h>

#include "ui/format.hpp"

using namespace ui;
using namespace ble;
using solix::ChargingStatus;

static void test_format_time_cases() {
  TEST_ASSERT_EQUAL_STRING("25h 00m", formatTimeRemaining(250, ChargingStatus::Discharging).c_str());
  TEST_ASSERT_EQUAL_STRING("4h 06m", formatTimeRemaining(41, ChargingStatus::Discharging).c_str());
  TEST_ASSERT_EQUAL_STRING("1h 00m", formatTimeRemaining(10, ChargingStatus::Charging).c_str());
  TEST_ASSERT_EQUAL_STRING("--", formatTimeRemaining(41, ChargingStatus::Idle).c_str());
  TEST_ASSERT_EQUAL_STRING("--", formatTimeRemaining(std::nullopt, ChargingStatus::Discharging).c_str());
  TEST_ASSERT_EQUAL_STRING("--", formatTimeRemaining(0, ChargingStatus::Charging).c_str());
}

static void test_format_watts() {
  TEST_ASSERT_EQUAL_STRING("318 W", formatWatts(318).c_str());
  TEST_ASSERT_EQUAL_STRING("0 W", formatWatts(0).c_str());
  TEST_ASSERT_EQUAL_STRING("-- W", formatWatts(std::nullopt).c_str());
}

static void test_ring_color_follows_net_power() {
  std::optional<solix::Telemetry> t = solix::Telemetry{};
  TEST_ASSERT_TRUE(ringColor(t, true) == RingColor::Blue);  // nothing in or out
  t->acInW = 100;
  t->solarInW = 20;
  t->powerOutW = 50;
  TEST_ASSERT_TRUE(ringColor(t, true) == RingColor::Green);  // 120 in, 50 out
  t->powerOutW = 120;
  TEST_ASSERT_TRUE(ringColor(t, true) == RingColor::Blue);  // balanced
  t->powerOutW = 121;
  TEST_ASSERT_TRUE(ringColor(t, true) == RingColor::Amber);
  t->acInW = 0;
  t->solarInW = 0;
  t->powerOutW = 3;
  TEST_ASSERT_TRUE(ringColor(t, true) == RingColor::Amber);
  TEST_ASSERT_TRUE(ringColor(t, false) == RingColor::Grey);  // not connected
  TEST_ASSERT_TRUE(ringColor(std::nullopt, true) == RingColor::Grey);
}

static void test_connecting_text_follows_link_progress() {
  TEST_ASSERT_EQUAL_STRING("Searching for S2000", connectingText(LinkState::Boot).c_str());
  TEST_ASSERT_EQUAL_STRING("Searching for S2000", connectingText(LinkState::Scanning).c_str());
  TEST_ASSERT_EQUAL_STRING("Searching for S2000", connectingText(LinkState::Lost).c_str());
  TEST_ASSERT_EQUAL_STRING("Connecting", connectingText(LinkState::Connecting).c_str());
  TEST_ASSERT_EQUAL_STRING("Securing link", connectingText(LinkState::Negotiating).c_str());
  TEST_ASSERT_EQUAL_STRING("Getting data", connectingText(LinkState::Subscribing).c_str());
  TEST_ASSERT_EQUAL_STRING("S2000 not found", connectingText(LinkState::Off).c_str());
}

static void test_no_connecting_screen_when_live_or_user_needed() {
  // Empty text means the connecting screen is not shown.
  TEST_ASSERT_EQUAL_STRING("", connectingText(LinkState::Live).c_str());
  TEST_ASSERT_EQUAL_STRING("", connectingText(LinkState::BindPrompt).c_str());
  TEST_ASSERT_EQUAL_STRING("", connectingText(LinkState::BindFailed).c_str());
  TEST_ASSERT_EQUAL_STRING("", connectingText(LinkState::BoundElsewhere).c_str());
}

static void test_status_lines() {
  TEST_ASSERT_EQUAL_STRING("Searching...", statusLine(LinkState::Scanning).c_str());
  TEST_ASSERT_EQUAL_STRING("Searching...", statusLine(LinkState::Lost).c_str());
  TEST_ASSERT_EQUAL_STRING("Searching...", statusLine(LinkState::Connecting).c_str());
  TEST_ASSERT_EQUAL_STRING("Searching...", statusLine(LinkState::Negotiating).c_str());
  TEST_ASSERT_EQUAL_STRING("Paired to phone \xE2\x80\xA2 tap to re-pair", statusLine(LinkState::BoundElsewhere).c_str());
  TEST_ASSERT_EQUAL_STRING("S2000 off or out of range", statusLine(LinkState::Off).c_str());
  TEST_ASSERT_EQUAL_STRING("Didn't pair. Tap to retry.", statusLine(LinkState::BindFailed).c_str());
  TEST_ASSERT_EQUAL_STRING("", statusLine(LinkState::Live).c_str());
}

static void test_ac_pill_text() {
  TEST_ASSERT_EQUAL_STRING("AC ON", acPillText(true, AcCmdState::Idle).c_str());
  TEST_ASSERT_EQUAL_STRING("AC OFF", acPillText(false, AcCmdState::Idle).c_str());
  TEST_ASSERT_EQUAL_STRING("AC --", acPillText(std::nullopt, AcCmdState::Idle).c_str());
  TEST_ASSERT_EQUAL_STRING("Sending...", acPillText(true, AcCmdState::Sending).c_str());
  TEST_ASSERT_EQUAL_STRING("No response", acPillText(true, AcCmdState::NoResponse).c_str());
}

static void test_time_remaining_needs_a_time_and_a_direction() {
  solix::Telemetry t;
  TEST_ASSERT_FALSE(hasTimeRemaining(t));  // nothing reported yet
  t.timeRemainingTenths = 41;
  t.charging = ChargingStatus::Idle;
  TEST_ASSERT_FALSE(hasTimeRemaining(t));  // pass-through: in equals out
  t.charging = ChargingStatus::Discharging;
  TEST_ASSERT_TRUE(hasTimeRemaining(t));
  t.charging = ChargingStatus::Charging;
  TEST_ASSERT_TRUE(hasTimeRemaining(t));
  t.timeRemainingTenths = 0;
  TEST_ASSERT_FALSE(hasTimeRemaining(t));
  // Whenever it is false the time line would read "--", and never otherwise.
  TEST_ASSERT_EQUAL_STRING("--", formatTimeRemaining(t.timeRemainingTenths, t.charging).c_str());
}

void run_format_tests() {
  RUN_TEST(test_time_remaining_needs_a_time_and_a_direction);
  RUN_TEST(test_format_time_cases);
  RUN_TEST(test_format_watts);
  RUN_TEST(test_ring_color_follows_net_power);
  RUN_TEST(test_status_lines);
  RUN_TEST(test_connecting_text_follows_link_progress);
  RUN_TEST(test_no_connecting_screen_when_live_or_user_needed);
  RUN_TEST(test_ac_pill_text);
}
