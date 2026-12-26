#include <unity.h>

#include <cstring>

#include "victron/shunt.hpp"

using namespace victron;

namespace {
// Packs fields one after another, least significant bit first.
struct Packer {
  uint8_t bytes[16] = {};
  size_t at = 0;
  void put(uint32_t v, int width) {
    for (int i = 0; i < width; ++i, ++at)
      if (v & (1u << i)) bytes[at >> 3] |= static_cast<uint8_t>(1u << (at & 7));
  }
};

Packer record(uint32_t minutes, uint32_t volts, uint32_t amps, uint32_t consumed, uint32_t soc) {
  Packer p;
  p.put(minutes, 16);
  p.put(volts, 16);
  p.put(0, 16);  // alarm
  p.put(0, 16);  // auxiliary input
  p.put(3, 2);   // auxiliary input disabled
  p.put(amps, 22);
  p.put(consumed, 20);
  p.put(soc, 10);
  return p;
}
}  // namespace

static void test_victron_parse_advert() {
  // From the victron-ble project's README, with the company number in front.
  const uint8_t mfg[] = {0xE1, 0x02, 0x10, 0x02, 0x89, 0xA3, 0x02, 0x41, 0x3B, 0xAF, 0xD0, 0x3B, 0xB2};
  Advert a;
  TEST_ASSERT_TRUE(parseAdvert(mfg, sizeof(mfg), a));
  TEST_ASSERT_EQUAL_HEX16(0xA389, a.model);
  TEST_ASSERT_EQUAL_HEX8(RECORD_BATTERY_MONITOR, a.recordType);
  TEST_ASSERT_EQUAL_HEX16(0x3B41, a.counter);
  TEST_ASSERT_EQUAL_HEX8(0xAF, a.keyCheck);
  TEST_ASSERT_EQUAL(3, a.cipherLen);
  TEST_ASSERT_EQUAL_HEX8(0xD0, a.cipher[0]);
  const uint8_t other[] = {0x4C, 0x00, 0x10, 0x02, 0x89, 0xA3, 0x02, 0x41, 0x3B, 0xAF, 0xD0, 0x3B, 0xB2};
  TEST_ASSERT_FALSE(parseAdvert(other, sizeof(other), a));
  TEST_ASSERT_FALSE(parseAdvert(mfg, 5, a));
}

static void test_victron_decode_discharging() {
  // 4 h 6 min left, 13.24 V, -12.345 A, 23.4 Ah consumed, 87.5 %.
  const Packer p = record(246, 1324, static_cast<uint32_t>(-12345) & 0x3FFFFF, 234, 875);
  Reading r;
  TEST_ASSERT_TRUE(decodeBatteryMonitor(p.bytes, sizeof(p.bytes), r));
  TEST_ASSERT_EQUAL(246, *r.minutesLeft);
  TEST_ASSERT_EQUAL(1324, *r.centivolts);
  TEST_ASSERT_EQUAL(-12345, *r.milliamps);
  TEST_ASSERT_EQUAL(234, *r.consumedDeciAh);
  TEST_ASSERT_EQUAL(875, *r.socTenths);
  TEST_ASSERT_EQUAL(-163, *powerWatts(r));
  TEST_ASSERT_EQUAL_STRING("87.5%", formatSoc(r).c_str());
  TEST_ASSERT_EQUAL_STRING("13.24 V", formatVolts(r).c_str());
  TEST_ASSERT_EQUAL_STRING("-12.3 A", formatAmps(r).c_str());
  TEST_ASSERT_EQUAL_STRING("-163 W", formatPower(r).c_str());
  TEST_ASSERT_EQUAL_STRING("23.4 Ah", formatConsumed(r).c_str());
  TEST_ASSERT_EQUAL_STRING("4h 6m", formatRemaining(r).c_str());
}

static void test_victron_decode_missing_values() {
  const Packer p = record(0xFFFF, 0x7FFF, 0x3FFFFF, 0xFFFFF, 0x3FF);
  Reading r;
  TEST_ASSERT_TRUE(decodeBatteryMonitor(p.bytes, sizeof(p.bytes), r));
  TEST_ASSERT_FALSE(r.minutesLeft.has_value());
  TEST_ASSERT_FALSE(r.centivolts.has_value());
  TEST_ASSERT_FALSE(r.milliamps.has_value());
  TEST_ASSERT_FALSE(r.consumedDeciAh.has_value());
  TEST_ASSERT_FALSE(r.socTenths.has_value());
  TEST_ASSERT_EQUAL_STRING("--", formatSoc(r).c_str());
  TEST_ASSERT_EQUAL_STRING("--", formatPower(r).c_str());
  TEST_ASSERT_EQUAL_STRING("--", formatRemaining(r).c_str());
  TEST_ASSERT_FALSE(decodeBatteryMonitor(p.bytes, 10, r));
}

static void test_victron_format_edges() {
  Reading r;
  r.milliamps = 450;
  TEST_ASSERT_EQUAL_STRING("0.45 A", formatAmps(r).c_str());
  r.milliamps = -3;
  TEST_ASSERT_EQUAL_STRING("0.00 A", formatAmps(r).c_str());
  r.milliamps = 25060;
  TEST_ASSERT_EQUAL_STRING("25.1 A", formatAmps(r).c_str());
  r.minutesLeft = 3 * 1440 + 125;
  TEST_ASSERT_EQUAL_STRING("3d 2h", formatRemaining(r).c_str());
  r.minutesLeft = 59;
  TEST_ASSERT_EQUAL_STRING("0h 59m", formatRemaining(r).c_str());
  r.centivolts = 1280;
  r.milliamps = 10000;
  TEST_ASSERT_EQUAL_STRING("128 W", formatPower(r).c_str());
}

void run_victron_tests() {
  RUN_TEST(test_victron_parse_advert);
  RUN_TEST(test_victron_decode_discharging);
  RUN_TEST(test_victron_decode_missing_values);
  RUN_TEST(test_victron_format_edges);
}
