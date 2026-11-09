#include <unity.h>

#include "ui/format.hpp"

using namespace ui;
using namespace ble;
using solix::ChargingStatus;

static void test_format_time_cases() {
  TEST_ASSERT_EQUAL_STRING("25h 00m to empty", formatTimeRemaining(250, ChargingStatus::Discharging).c_str());
  TEST_ASSERT_EQUAL_STRING("4h 06m to empty", formatTimeRemaining(41, ChargingStatus::Discharging).c_str());
  TEST_ASSERT_EQUAL_STRING("1h 00m to full", formatTimeRemaining(10, ChargingStatus::Charging).c_str());
  TEST_ASSERT_EQUAL_STRING("--", formatTimeRemaining(41, ChargingStatus::Idle).c_str());
  TEST_ASSERT_EQUAL_STRING("--", formatTimeRemaining(std::nullopt, ChargingStatus::Discharging).c_str());
  TEST_ASSERT_EQUAL_STRING("--", formatTimeRemaining(0, ChargingStatus::Charging).c_str());
}

static void test_format_watts() {
  TEST_ASSERT_EQUAL_STRING("318 W", formatWatts(318).c_str());
  TEST_ASSERT_EQUAL_STRING("0 W", formatWatts(0).c_str());
  TEST_ASSERT_EQUAL_STRING("-- W", formatWatts(std::nullopt).c_str());
}

static void test_ring_color_thresholds() {
  TEST_ASSERT_TRUE(ringColor(100, true) == RingColor::Green);
  TEST_ASSERT_TRUE(ringColor(20, true) == RingColor::Green);
  TEST_ASSERT_TRUE(ringColor(19, true) == RingColor::Amber);
  TEST_ASSERT_TRUE(ringColor(10, true) == RingColor::Amber);
  TEST_ASSERT_TRUE(ringColor(9, true) == RingColor::Red);
  TEST_ASSERT_TRUE(ringColor(50, false) == RingColor::Grey);
  TEST_ASSERT_TRUE(ringColor(std::nullopt, true) == RingColor::Grey);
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

void run_format_tests() {
  RUN_TEST(test_format_time_cases);
  RUN_TEST(test_format_watts);
  RUN_TEST(test_ring_color_thresholds);
  RUN_TEST(test_status_lines);
  RUN_TEST(test_ac_pill_text);
}
