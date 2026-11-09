#include <unity.h>

#include "../vectors.hpp"
#include "solix/bytes.hpp"
#include "solix/telemetry.hpp"
#include "solix/tlv.hpp"

using namespace solix;

static Telemetry decodeHex(const char* hex) {
  Bytes raw = fromHex(hex);
  return decodeTelemetry(parseTlv(raw.data(), raw.size()));
}

static void test_real_frame() {
  Telemetry t = decodeHex(vec::V8_TELEMETRY_PLAIN);
  TEST_ASSERT_EQUAL_STRING("APCDPTC0G27400469", t.serial.c_str());
  TEST_ASSERT_EQUAL_STRING("AS220", t.model.c_str());
  TEST_ASSERT_EQUAL_UINT8(100, t.soc.value());
  TEST_ASSERT_EQUAL_UINT8(100, t.health.value());
  TEST_ASSERT_TRUE(t.charging == ChargingStatus::Idle);
  TEST_ASSERT_EQUAL_INT8(26, t.temperatureC.value());
  TEST_ASSERT_EQUAL_UINT16(55, t.powerOutW.value());
  TEST_ASSERT_EQUAL_UINT16(55, t.acInW.value());
  TEST_ASSERT_TRUE(t.acOutputOn.value());
  TEST_ASSERT_EQUAL_UINT16(55, t.acOutW.value());
  TEST_ASSERT_EQUAL_UINT16(0, t.solarInW.value());
  TEST_ASSERT_FALSE(t.usbOutputOn.value());
  TEST_ASSERT_EQUAL_UINT16(0, t.usbW.value());
  TEST_ASSERT_EQUAL_UINT16(0, t.timeRemainingTenths.value());
  TEST_ASSERT_TRUE(t.acInputConnected.value());
  TEST_ASSERT_EQUAL_UINT8(100, t.socMax.value());
  TEST_ASSERT_EQUAL_UINT8(1, t.socMin.value());
  TEST_ASSERT_EQUAL_UINT16(55, t.inputW().value());
  TEST_ASSERT_EQUAL_UINT16(55, t.outputW().value());
}

static void test_time_remaining_tenths() {
  TlvMap m{{0xa6, fromHex("043d000000000013016401000000")}};
  Telemetry t = decodeTelemetry(m);
  TEST_ASSERT_EQUAL_UINT16(275, t.timeRemainingTenths.value());
}

static void test_missing_tlvs_are_nullopt() {
  TlvMap m{{0xa1, fromHex("31")}};
  Telemetry t = decodeTelemetry(m);
  TEST_ASSERT_FALSE(t.soc.has_value());
  TEST_ASSERT_FALSE(t.health.has_value());
  TEST_ASSERT_FALSE(t.temperatureC.has_value());
  TEST_ASSERT_TRUE(t.charging == ChargingStatus::Unknown);
  TEST_ASSERT_FALSE(t.powerOutW.has_value());
  TEST_ASSERT_FALSE(t.acInW.has_value());
  TEST_ASSERT_FALSE(t.timeRemainingTenths.has_value());
  TEST_ASSERT_FALSE(t.acOutputOn.has_value());
  TEST_ASSERT_FALSE(t.acOutW.has_value());
  TEST_ASSERT_FALSE(t.solarInW.has_value());
  TEST_ASSERT_FALSE(t.usbOutputOn.has_value());
  TEST_ASSERT_FALSE(t.usbW.has_value());
  TEST_ASSERT_FALSE(t.acInputConnected.has_value());
  TEST_ASSERT_FALSE(t.socMax.has_value());
  TEST_ASSERT_FALSE(t.socMin.has_value());
  TEST_ASSERT_TRUE(t.serial.empty());
  TEST_ASSERT_TRUE(t.model.empty());
  TEST_ASSERT_FALSE(t.inputW().has_value());
  TEST_ASSERT_FALSE(t.outputW().has_value());
}

static void test_output_fallback() {
  // a7: 04 01 <ac watts LE 300> ... ; aa: 04 01 <usb watts LE 18>
  TlvMap m{{0xa7, fromHex("04012c010000")}, {0xaa, fromHex("04011200")}};
  Telemetry t = decodeTelemetry(m);
  TEST_ASSERT_FALSE(t.powerOutW.has_value());
  TEST_ASSERT_EQUAL_UINT16(318, t.outputW().value());
}

static void test_input_sums_ac_and_solar() {
  TlvMap m{{0xa6, fromHex("0400006901000000000000000000")}, {0xa8, fromHex("04011900")}};
  Telemetry t = decodeTelemetry(m);
  TEST_ASSERT_EQUAL_UINT16(361, t.acInW.value());
  TEST_ASSERT_EQUAL_UINT16(25, t.solarInW.value());
  TEST_ASSERT_EQUAL_UINT16(386, t.inputW().value());
}

static void test_short_a5_does_not_crash() {
  TlvMap m{{0xa5, fromHex("041a")}};
  Telemetry t = decodeTelemetry(m);
  TEST_ASSERT_EQUAL_INT8(26, t.temperatureC.value());
  TEST_ASSERT_FALSE(t.soc.has_value());
}

void run_telemetry_tests() {
  RUN_TEST(test_real_frame);
  RUN_TEST(test_time_remaining_tenths);
  RUN_TEST(test_missing_tlvs_are_nullopt);
  RUN_TEST(test_output_fallback);
  RUN_TEST(test_input_sums_ac_and_solar);
  RUN_TEST(test_short_a5_does_not_crash);
}
