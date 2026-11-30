#include <unity.h>

#include "board/button_logic.hpp"
#include "config.hpp"

using namespace board;

static void test_wake_on_press_edge_only() {
  ButtonLogic b;
  TEST_ASSERT_TRUE(b.update(false, 0) == ButtonLogic::Out::None);
  TEST_ASSERT_TRUE(b.update(true, 100) == ButtonLogic::Out::Wake);
  TEST_ASSERT_TRUE(b.update(true, 200) == ButtonLogic::Out::None);
  TEST_ASSERT_TRUE(b.update(false, 300) == ButtonLogic::Out::None);
  TEST_ASSERT_TRUE(b.update(true, 400) == ButtonLogic::Out::Wake);
}

static void test_factory_reset_once_at_5s() {
  ButtonLogic b;
  b.update(true, 1000);
  TEST_ASSERT_TRUE(b.update(true, 1000 + timing::FACTORY_RESET_HOLD_MS - 1) == ButtonLogic::Out::None);
  TEST_ASSERT_TRUE(b.update(true, 1000 + timing::FACTORY_RESET_HOLD_MS) == ButtonLogic::Out::FactoryReset);
  TEST_ASSERT_TRUE(b.update(true, 1000 + timing::FACTORY_RESET_HOLD_MS + 500) == ButtonLogic::Out::None);
  b.update(false, 9000);
  TEST_ASSERT_TRUE(b.update(true, 9100) == ButtonLogic::Out::Wake);
}

static void test_sleeps_20s_after_last_activity() {
  SleepPolicy p;
  p.activity(1000);
  TEST_ASSERT_FALSE(p.shouldSleep(1000 + timing::SLEEP_AFTER_MS - 1, false));
  TEST_ASSERT_TRUE(p.shouldSleep(1000 + timing::SLEEP_AFTER_MS, false));
}

static void test_activity_restarts_sleep_countdown() {
  SleepPolicy p;
  p.activity(0);
  TEST_ASSERT_TRUE(p.shouldSleep(100000, false));
  p.activity(100000);
  TEST_ASSERT_FALSE(p.shouldSleep(100001, false));
  TEST_ASSERT_TRUE(p.shouldSleep(100000 + timing::SLEEP_AFTER_MS, false));
}

static void test_inhibit_blocks_sleep_and_restarts_countdown() {
  SleepPolicy p;
  p.activity(0);
  TEST_ASSERT_FALSE(p.shouldSleep(50000, true));   // pairing prompt on screen
  TEST_ASSERT_FALSE(p.shouldSleep(50001, false));  // countdown starts when it clears
  TEST_ASSERT_TRUE(p.shouldSleep(50000 + timing::SLEEP_AFTER_MS, false));
}

void run_button_logic_tests() {
  RUN_TEST(test_wake_on_press_edge_only);
  RUN_TEST(test_factory_reset_once_at_5s);
  RUN_TEST(test_sleeps_20s_after_last_activity);
  RUN_TEST(test_activity_restarts_sleep_countdown);
  RUN_TEST(test_inhibit_blocks_sleep_and_restarts_countdown);
}
