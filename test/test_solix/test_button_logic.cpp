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

static void test_backlight_dims_after_60s() {
  BacklightPolicy p;
  p.activity(1000);
  TEST_ASSERT_EQUAL(100, p.percent(1000 + timing::BACKLIGHT_DIM_AFTER_MS - 1));
  TEST_ASSERT_FALSE(p.dimmed(1000 + timing::BACKLIGHT_DIM_AFTER_MS - 1));
  TEST_ASSERT_EQUAL(timing::BACKLIGHT_DIM_PERCENT, p.percent(1000 + timing::BACKLIGHT_DIM_AFTER_MS));
  TEST_ASSERT_TRUE(p.dimmed(1000 + timing::BACKLIGHT_DIM_AFTER_MS));
}

static void test_activity_restores_full() {
  BacklightPolicy p;
  p.activity(0);
  TEST_ASSERT_TRUE(p.dimmed(100000));
  p.activity(100000);
  TEST_ASSERT_FALSE(p.dimmed(100001));
  TEST_ASSERT_EQUAL(100, p.percent(100001));
}

void run_button_logic_tests() {
  RUN_TEST(test_wake_on_press_edge_only);
  RUN_TEST(test_factory_reset_once_at_5s);
  RUN_TEST(test_backlight_dims_after_60s);
  RUN_TEST(test_activity_restores_full);
}
