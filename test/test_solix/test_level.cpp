#include <unity.h>

#include <cmath>

#include "level/level.hpp"

using namespace level;

namespace {
constexpr float RAD = 0.01745329f;
}

static void test_level_flat() {
  Tilt t = tilt({0, 0, 1}, Posture::Flat);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, t.pitch);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, t.roll);
  // Front (the right edge) raised 2 degrees: up leans towards +x.
  t = tilt({std::sin(2 * RAD), 0, std::cos(2 * RAD)}, Posture::Flat);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 2.0f, t.pitch);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, t.roll);
  // Right side of the van raised 3 degrees: up leans towards -y.
  t = tilt({0, -std::sin(3 * RAD), std::cos(3 * RAD)}, Posture::Flat);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, -3.0f, t.roll);
  TEST_ASSERT_EQUAL_STRING("Right high", rollText(t.roll));
}

static void test_level_standing_uses_zero() {
  // Standing and leaning back 25 degrees in a level van.
  const Vec3 rest{0, std::cos(25 * RAD), std::sin(25 * RAD)};
  const Tilt zero = tilt(rest, Posture::Standing);
  Tilt t = relativeTo(tilt(rest, Posture::Standing), zero);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, t.pitch);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, t.roll);
  // The van's left side raised 2 degrees: the board leans back 2 degrees less.
  t = relativeTo(tilt({0, std::cos(23 * RAD), std::sin(23 * RAD)}, Posture::Standing), zero);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 2.0f, t.roll);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, t.pitch);
  // The rear raised 1.5 degrees: up leans towards -x.
  t = relativeTo(tilt({-std::sin(1.5f * RAD), std::cos(25 * RAD) * std::cos(1.5f * RAD),
                       std::sin(25 * RAD) * std::cos(1.5f * RAD)},
                      Posture::Standing),
                 zero);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, -1.5f, t.pitch);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, t.roll);
  TEST_ASSERT_EQUAL_STRING("Rear high", pitchText(t.pitch));
}

static void test_level_posture() {
  TEST_ASSERT_TRUE(detectPosture({0, 0, 1}, Posture::Standing) == Posture::Flat);
  TEST_ASSERT_TRUE(detectPosture({0, std::cos(25 * RAD), std::sin(25 * RAD)}, Posture::Flat) == Posture::Standing);
  // 35 degrees from flat is in between: it stays as it was.
  const Vec3 between{0, std::sin(35 * RAD), std::cos(35 * RAD)};
  TEST_ASSERT_TRUE(detectPosture(between, Posture::Flat) == Posture::Flat);
  TEST_ASSERT_TRUE(detectPosture(between, Posture::Standing) == Posture::Standing);
  TEST_ASSERT_TRUE(detectPosture({0, 0, 0}, Posture::Standing) == Posture::Standing);  // no reading
}

static void test_level_text_and_smoothing() {
  TEST_ASSERT_EQUAL_STRING("1.8", formatDegrees(1.84f).c_str());
  TEST_ASSERT_EQUAL_STRING("1.8", formatDegrees(-1.84f).c_str());
  TEST_ASSERT_EQUAL_STRING("0.0", formatDegrees(-0.04f).c_str());
  TEST_ASSERT_EQUAL_STRING("12.5", formatDegrees(12.46f).c_str());
  TEST_ASSERT_EQUAL_STRING("Level", pitchText(0.04f));
  TEST_ASSERT_EQUAL_STRING("Front high", pitchText(0.06f));
  TEST_ASSERT_EQUAL_STRING("Left high", rollText(1.0f));
  Smoother s(0.5f);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, s.add({1, 0, 0}).x);  // the first sample is taken whole
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.5f, s.add({0, 0, 0}).x);
  s.reset();
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 3.0f, s.add({3, 0, 0}).x);
}

void run_level_tests() {
  RUN_TEST(test_level_flat);
  RUN_TEST(test_level_standing_uses_zero);
  RUN_TEST(test_level_posture);
  RUN_TEST(test_level_text_and_smoothing);
}
