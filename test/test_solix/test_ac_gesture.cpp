#include <unity.h>

#include "config.hpp"
#include "ui/ac_gesture.hpp"

using namespace ui;

static void test_hold_1s_shows_confirm() {
  AcGesture g;
  g.press(1000, false);
  TEST_ASSERT_TRUE(g.state() == AcUi::Holding);
  g.tick(1000 + timing::AC_LONG_PRESS_MS - 1);
  TEST_ASSERT_TRUE(g.state() == AcUi::Holding);
  g.tick(1000 + timing::AC_LONG_PRESS_MS);
  TEST_ASSERT_TRUE(g.state() == AcUi::Confirm);
  g.release(1000 + timing::AC_LONG_PRESS_MS + 50);
  TEST_ASSERT_TRUE(g.state() == AcUi::Confirm);  // release after confirm keeps overlay
}

static void test_release_early_cancels() {
  AcGesture g;
  g.press(1000, false);
  g.tick(1500);
  g.release(1600);
  TEST_ASSERT_TRUE(g.state() == AcUi::Idle);
  TEST_ASSERT_EQUAL(0, g.holdPercent());
}

static void test_hold_percent_at_500ms_is_50() {
  AcGesture g;
  g.press(1000, false);
  g.tick(1500);
  TEST_ASSERT_EQUAL(50, g.holdPercent());
  g.tick(1000 + timing::AC_LONG_PRESS_MS);
  TEST_ASSERT_EQUAL(100, g.holdPercent());
}

static void test_confirm_autocancel_8s() {
  AcGesture g;
  g.press(1000, false);
  g.tick(2000);
  TEST_ASSERT_TRUE(g.state() == AcUi::Confirm);
  g.tick(2000 + timing::AC_CONFIRM_TIMEOUT_MS - 1);
  TEST_ASSERT_TRUE(g.state() == AcUi::Confirm);
  g.tick(2000 + timing::AC_CONFIRM_TIMEOUT_MS);
  TEST_ASSERT_TRUE(g.state() == AcUi::Idle);
}

static void test_yes_emits_toggle_once() {
  AcGesture g;
  g.press(1000, false);
  g.tick(2000);
  TEST_ASSERT_FALSE(g.consumeToggleRequest());
  g.confirmYes();
  TEST_ASSERT_TRUE(g.state() == AcUi::Sending);
  TEST_ASSERT_TRUE(g.consumeToggleRequest());
  TEST_ASSERT_FALSE(g.consumeToggleRequest());
  g.commandFinished();
  TEST_ASSERT_TRUE(g.state() == AcUi::Idle);
}

static void test_cancel_returns_idle() {
  AcGesture g;
  g.press(1000, false);
  g.tick(2000);
  g.confirmCancel();
  TEST_ASSERT_TRUE(g.state() == AcUi::Idle);
  TEST_ASSERT_FALSE(g.consumeToggleRequest());
}

static void test_press_while_dimmed_ignored() {
  AcGesture g;
  g.press(1000, true);
  TEST_ASSERT_TRUE(g.state() == AcUi::Idle);
  g.tick(2500);
  TEST_ASSERT_TRUE(g.state() == AcUi::Idle);
  g.release(2600);
  TEST_ASSERT_TRUE(g.state() == AcUi::Idle);
}

static void test_press_while_sending_ignored() {
  AcGesture g;
  g.press(1000, false);
  g.tick(2000);
  g.confirmYes();
  g.consumeToggleRequest();
  g.press(3000, false);
  TEST_ASSERT_TRUE(g.state() == AcUi::Sending);
}

void run_ac_gesture_tests() {
  RUN_TEST(test_hold_1s_shows_confirm);
  RUN_TEST(test_release_early_cancels);
  RUN_TEST(test_hold_percent_at_500ms_is_50);
  RUN_TEST(test_confirm_autocancel_8s);
  RUN_TEST(test_yes_emits_toggle_once);
  RUN_TEST(test_cancel_returns_idle);
  RUN_TEST(test_press_while_dimmed_ignored);
  RUN_TEST(test_press_while_sending_ignored);
}
