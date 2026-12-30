#include <unity.h>

#include "victron/protect.hpp"

using namespace victron::protect;

static void test_protect_frames() {
  uint8_t f[8];
  TEST_ASSERT_EQUAL(6, getFrame(REG_MODE, f));
  const uint8_t get[] = {0x05, 0x00, 0x81, 0x19, 0x02, 0x00};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(get, f, 6);
  getFrame(REG_OUTPUT, f);
  TEST_ASSERT_EQUAL_HEX8(0xED, f[4]);
  TEST_ASSERT_EQUAL_HEX8(0xA8, f[5]);
  TEST_ASSERT_EQUAL(8, setModeFrame(MODE_OFF, f));
  const uint8_t set[] = {0x06, 0x00, 0x82, 0x19, 0x02, 0x00, 0x41, 0x04};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(set, f, 8);
}

static void test_protect_find_value() {
  // Two values in one reply: register 0x0200 = 03, and 0x0100 = 00 b0 a3 ff.
  const uint8_t reply[] = {0x08, 0x00, 0x19, 0x02, 0x00, 0x41, 0x03,
                           0x08, 0x00, 0x19, 0x01, 0x00, 0x44, 0x00, 0xb0, 0xa3, 0xff};
  uint8_t out[8];
  size_t len = 0;
  TEST_ASSERT_TRUE(findValue(reply, sizeof(reply), 0, REG_MODE, out, sizeof(out), &len));
  TEST_ASSERT_EQUAL(1, len);
  TEST_ASSERT_EQUAL_HEX8(MODE_ON, out[0]);
  TEST_ASSERT_TRUE(findValue(reply, sizeof(reply), 0, REG_PRODUCT, out, sizeof(out), &len));
  TEST_ASSERT_EQUAL(4, len);
  TEST_ASSERT_EQUAL_HEX8(0xb0, out[1]);
  // Not there, another device's, too big for the buffer, cut short.
  TEST_ASSERT_FALSE(findValue(reply, sizeof(reply), 0, REG_OUTPUT, out, sizeof(out), &len));
  TEST_ASSERT_FALSE(findValue(reply, sizeof(reply), 1, REG_MODE, out, sizeof(out), &len));
  TEST_ASSERT_FALSE(findValue(reply, sizeof(reply), 0, REG_PRODUCT, out, 2, &len));
  TEST_ASSERT_FALSE(findValue(reply, sizeof(reply) - 2, 0, REG_MODE, out, sizeof(out), &len));
  const uint8_t junk[] = {0x1f, 0x00};
  TEST_ASSERT_FALSE(findValue(junk, sizeof(junk), 0, REG_MODE, out, sizeof(out), &len));
}

static void test_protect_session() {
  uint32_t devices = 0, subscribed = 0;
  bool rejected = false;
  // The device list: instance 0 of kind 1.
  const uint8_t list[] = {0x02, 0x82, 0x00, 0x01};
  TEST_ASSERT_TRUE(sessionFrame(list, sizeof(list), &devices, &subscribed, 0, 255, 0, &rejected));
  TEST_ASSERT_EQUAL_HEX32(1, devices);
  // A subscription to instance 0 acknowledged.
  const uint8_t ack[] = {0x07, 0x00, 0x03, 0x00};
  TEST_ASSERT_TRUE(sessionFrame(ack, sizeof(ack), &devices, &subscribed, 0, 0, 0, &rejected));
  TEST_ASSERT_EQUAL_HEX32(1, subscribed);
  TEST_ASSERT_FALSE(rejected);
  // A request for the mode register refused (status 1).
  const uint8_t refused[] = {0x09, 0x00, 0x19, 0x02, 0x00, 0x01};
  TEST_ASSERT_TRUE(sessionFrame(refused, sizeof(refused), &devices, &subscribed, 0, 255, REG_MODE, &rejected));
  TEST_ASSERT_TRUE(rejected);
  const uint8_t junk[] = {0x05, 0x00};
  TEST_ASSERT_FALSE(sessionFrame(junk, sizeof(junk), &devices, &subscribed, 0, 255, 0, &rejected));
}

static void test_protect_flow() {
  Flow f;
  const uint8_t info[] = {0x00, 0x01, 0x00, 0x08, 0x40, 0x14, 0x00};
  TEST_ASSERT_TRUE(f.init(info, sizeof(info)));
  TEST_ASSERT_FALSE(f.takeTx());  // no credits until the device grants some
  const uint8_t grant[] = {0xf9, 0x02};
  TEST_ASSERT_TRUE(f.control(grant, 2));
  TEST_ASSERT_TRUE(f.takeTx());
  TEST_ASSERT_TRUE(f.takeTx());
  TEST_ASSERT_FALSE(f.takeTx());
  for (int i = 0; i < 31; ++i) f.chunkReceived();
  TEST_ASSERT_EQUAL(0, f.creditsToReturn());
  f.chunkReceived();
  TEST_ASSERT_EQUAL(32, f.creditsToReturn());
  TEST_ASSERT_EQUAL(0, f.creditsToReturn());
  // A grant beyond the stated limit, or an abort, ends the session.
  const uint8_t tooMany[] = {0xf9, 0x09};
  TEST_ASSERT_FALSE(f.control(tooMany, 2));
  Flow g;
  TEST_ASSERT_TRUE(g.init(info, sizeof(info)));
  const uint8_t abort[] = {0xf7};
  TEST_ASSERT_FALSE(g.control(abort, 1));
  const uint8_t bad[] = {0x01, 0x01, 0x00, 0x08, 0x40, 0x14, 0x00};
  TEST_ASSERT_FALSE(g.init(bad, sizeof(bad)));
}

void run_protect_tests() {
  RUN_TEST(test_protect_frames);
  RUN_TEST(test_protect_find_value);
  RUN_TEST(test_protect_session);
  RUN_TEST(test_protect_flow);
}
