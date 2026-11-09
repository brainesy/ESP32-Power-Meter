#include <unity.h>

#include "store/epoch.hpp"

using namespace store;

static void test_start_epoch_uses_build_time_when_nothing_saved() {
  TEST_ASSERT_EQUAL_UINT32(1'800'000'000u, chooseStartEpoch(1'800'000'000u, 0));
}

static void test_start_epoch_never_goes_backwards() {
  // Saved high-water mark later than the build time: resume after it, plus margin.
  TEST_ASSERT_EQUAL_UINT32(1'800'100'000u + EPOCH_RESUME_MARGIN_S, chooseStartEpoch(1'800'000'000u, 1'800'100'000u));
}

static void test_start_epoch_ignores_older_saved_value() {
  TEST_ASSERT_EQUAL_UINT32(1'800'000'000u, chooseStartEpoch(1'800'000'000u, 1'700'000'000u));
}

void run_epoch_tests() {
  RUN_TEST(test_start_epoch_uses_build_time_when_nothing_saved);
  RUN_TEST(test_start_epoch_never_goes_backwards);
  RUN_TEST(test_start_epoch_ignores_older_saved_value);
}
