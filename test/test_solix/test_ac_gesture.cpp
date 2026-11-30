#include <unity.h>

#include "config.hpp"
#include "ui/ac_gesture.hpp"

using namespace ui;

static void test_tap_shows_confirm() {
  AcGesture g;
  g.press(1000, false);
  TEST_ASSERT_TRUE(g.state() == AcUi::Pressed);
  g.tick(1050);
  TEST_ASSERT_TRUE(g.state() == AcUi::Pressed);  // nothing happens until the finger lifts
  g.release(1100);
  TEST_ASSERT_TRUE(g.state() == AcUi::Confirm);
}

static void test_press_lost_cancels() {
  AcGesture g;
  g.press(1000, false);
  g.pressLost();
  TEST_ASSERT_TRUE(g.state() == AcUi::Idle);
  g.release(1100);
  TEST_ASSERT_TRUE(g.state() == AcUi::Idle);
}

static void test_confirm_autocancel_8s() {
  AcGesture g;
  g.press(1000, false);
  g.release(2000);
  TEST_ASSERT_TRUE(g.state() == AcUi::Confirm);
  g.tick(2000 + timing::AC_CONFIRM_TIMEOUT_MS - 1);
  TEST_ASSERT_TRUE(g.state() == AcUi::Confirm);
  g.tick(2000 + timing::AC_CONFIRM_TIMEOUT_MS);
  TEST_ASSERT_TRUE(g.state() == AcUi::Idle);
}

static void test_yes_emits_toggle_once() {
  AcGesture g;
  g.press(1000, false);
  g.release(2000);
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
  g.release(2000);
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
  g.release(2000);
  g.confirmYes();
  g.consumeToggleRequest();
  g.press(3000, false);
  TEST_ASSERT_TRUE(g.state() == AcUi::Sending);
}

void run_ac_gesture_tests() {
  RUN_TEST(test_tap_shows_confirm);
  RUN_TEST(test_press_lost_cancels);
  RUN_TEST(test_confirm_autocancel_8s);
  RUN_TEST(test_yes_emits_toggle_once);
  RUN_TEST(test_cancel_returns_idle);
  RUN_TEST(test_press_while_dimmed_ignored);
  RUN_TEST(test_press_while_sending_ignored);
}
