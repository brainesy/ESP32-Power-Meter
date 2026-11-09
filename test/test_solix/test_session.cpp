#include <unity.h>

#include "../vectors.hpp"
#include "solix/bytes.hpp"
#include "solix/crypto_fake.hpp"
#include "solix/packet.hpp"
#include "solix/session.hpp"

using namespace solix;

namespace {
constexpr uint32_t TS = vec::V3_TS_VALUE;  // 0x6a8e1fb6

Bytes fakeTagged(const Bytes& pt) {
  Bytes out = pt;
  out.insert(out.end(), GCM_TAG_LEN, FakeCrypto::TAG_BYTE);
  return out;
}

// Plaintext of a fake-encrypted reply packet (strip framing and fake tag).
std::string plainOf(const Bytes& pkt) {
  auto p = splitPacket(pkt);
  if (!p) return "<bad packet>";
  Bytes pl(p->payload.begin(), p->payload.end() - GCM_TAG_LEN);
  return toHex(pl);
}

uint16_t cmdOf(const Bytes& pkt) { return splitPacket(pkt)->cmd; }

Session makeSession(FakeCrypto& c, bool bind) {
  return Session(c, SessionConfig{vec::V6_UUID, bind, "GMT0"}, TS);
}

// Drives the session through the stages before 0x4821 so a shared secret exists.
void feedToSecret(Session& s) {
  s.onNegotiationPacket(0x4801, fakeTagged(fromHex("00")));
  s.onNegotiationPacket(0x4803, fakeTagged(fromHex("00")));
  s.onNegotiationPacket(0x4829, fakeTagged(fromHex(vec::V1_INFO_PLAINTEXT)));
  s.onNegotiationPacket(0x4805, fakeTagged(fromHex("00")));
  Bytes devpub = fromHex(vec::V4_DEV_PUB);
  Bytes pl = fromHex("00a140");
  append(pl, devpub);
  s.onNegotiationPacket(0x4821, fakeTagged(pl));
}
}  // namespace

static void test_start_is_4001_with_ts() {
  FakeCrypto c;
  Session s = makeSession(c, false);
  Bytes pkt = s.start();
  TEST_ASSERT_EQUAL_HEX16(0x4001, cmdOf(pkt));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(PATTERN_NEGOTIATION.data(), splitPacket(pkt)->pattern.data(), 3);
  TEST_ASSERT_EQUAL_STRING(vec::V3_STAGE01_PLAIN, plainOf(pkt).c_str());
}

static void test_4801_replies_4003() {
  FakeCrypto c;
  Session s = makeSession(c, false);
  auto out = s.onNegotiationPacket(0x4801, fakeTagged(fromHex("00")));
  TEST_ASSERT_EQUAL(1, out.size());
  TEST_ASSERT_EQUAL_HEX16(0x4003, cmdOf(out[0]));
  TEST_ASSERT_EQUAL_STRING("a104b61f8e6aa30120a40200f0", plainOf(out[0]).c_str());
}

static void test_4803_replies_4029() {
  FakeCrypto c;
  Session s = makeSession(c, false);
  auto out = s.onNegotiationPacket(0x4803, fakeTagged(fromHex("00")));
  TEST_ASSERT_EQUAL_HEX16(0x4029, cmdOf(out[0]));
  TEST_ASSERT_EQUAL_STRING("a104b61f8e6a", plainOf(out[0]).c_str());
}

static void test_4829_captures_serial_and_replies_4005() {
  FakeCrypto c;
  Session s = makeSession(c, false);
  auto out = s.onNegotiationPacket(0x4829, fakeTagged(fromHex(vec::V1_INFO_PLAINTEXT)));
  TEST_ASSERT_EQUAL_STRING(vec::V6_SERIAL, s.deviceSerial().c_str());
  TEST_ASSERT_EQUAL_HEX16(0x4005, cmdOf(out[0]));
  TEST_ASSERT_EQUAL_STRING("a104b61f8e6aa30120a402fd00a50144a60102", plainOf(out[0]).c_str());
}

static void test_4805_sends_64_byte_pubkey() {
  FakeCrypto c;
  Session s = makeSession(c, false);
  auto out = s.onNegotiationPacket(0x4805, fakeTagged(fromHex("00")));
  TEST_ASSERT_EQUAL_HEX16(0x4021, cmdOf(out[0]));
  std::string pl = plainOf(out[0]);
  TEST_ASSERT_EQUAL(2 * (2 + 64), pl.size());
  TEST_ASSERT_EQUAL_STRING("a140", pl.substr(0, 4).c_str());
  TEST_ASSERT_EQUAL_STRING("11111111", pl.substr(4, 8).c_str());  // FakeCrypto pubkey
}

static void test_4821_derives_secret_and_sends_4022_with_uuid_in_bind_mode() {
  FakeCrypto c;
  Session s = makeSession(c, true);
  TEST_ASSERT_FALSE(s.hasSharedSecret());
  Bytes pl = fromHex("00a140");
  append(pl, fromHex(vec::V4_DEV_PUB));
  auto out = s.onNegotiationPacket(0x4821, fakeTagged(pl));
  TEST_ASSERT_TRUE(s.hasSharedSecret());
  TEST_ASSERT_EQUAL_HEX16(0x4022, cmdOf(out[0]));
  // a1 04 ts | a2 24 uuid | a3 04 40 38 00 00 | a5 04 "GMT0"
  std::string expect = std::string("a104b61f8e6a") + "a224" + toHex(Bytes(vec::V6_UUID, vec::V6_UUID + 36)) +
                       "a30440380000" + "a504474d5430";
  TEST_ASSERT_EQUAL_STRING(expect.c_str(), plainOf(out[0]).c_str());
}

static void test_4821_omits_uuid_when_not_binding() {
  FakeCrypto c;
  Session s = makeSession(c, false);
  Bytes pl = fromHex("00a140");
  append(pl, fromHex(vec::V4_DEV_PUB));
  auto out = s.onNegotiationPacket(0x4821, fakeTagged(pl));
  TEST_ASSERT_EQUAL_STRING("a104b61f8e6aa30440380000a504474d5430", plainOf(out[0]).c_str());
}

static void test_4822_replies_4027_with_uuid() {
  FakeCrypto c;
  Session s = makeSession(c, false);
  feedToSecret(s);
  auto out = s.onNegotiationPacket(0x4822, fakeTagged(fromHex("00")));
  TEST_ASSERT_EQUAL_HEX16(0x4027, cmdOf(out[0]));
  std::string expect = std::string("a104b61f8e6a") + "a224" + toHex(Bytes(vec::V6_UUID, vec::V6_UUID + 36));
  TEST_ASSERT_EQUAL_STRING(expect.c_str(), plainOf(out[0]).c_str());
}

static void test_4827_bind_payload() {
  FakeCrypto c;
  Session s = makeSession(c, true);
  feedToSecret(s);
  auto out = s.onNegotiationPacket(0x4827, fakeTagged(fromHex("00")));
  TEST_ASSERT_EQUAL_HEX16(0x4023, cmdOf(out[0]));
  TEST_ASSERT_EQUAL_STRING(vec::V6_BIND_PLAIN, plainOf(out[0]).c_str());
}

static void test_4827_normal_payload() {
  FakeCrypto c;
  Session s = makeSession(c, false);
  feedToSecret(s);
  auto out = s.onNegotiationPacket(0x4827, fakeTagged(fromHex("00")));
  TEST_ASSERT_EQUAL_HEX16(0x4023, cmdOf(out[0]));
  TEST_ASSERT_EQUAL_STRING("a10121a2020401fe04b61f8e6a", plainOf(out[0]).c_str());
}

static void test_4823_sets_authed_and_updates_serial() {
  FakeCrypto c;
  Session s = makeSession(c, false);
  feedToSecret(s);
  TEST_ASSERT_FALSE(s.authed());
  // 00 a1 11 <serial 17 bytes>
  Bytes pl = fromHex("00a111");
  append(pl, std::string_view("APCDPTC0G27400470"));
  auto out = s.onNegotiationPacket(0x4823, fakeTagged(pl));
  TEST_ASSERT_TRUE(s.authed());
  TEST_ASSERT_EQUAL(0, out.size());
  TEST_ASSERT_EQUAL_STRING("APCDPTC0G27400470", s.deviceSerial().c_str());
}

static void test_repeat_4827_after_auth_ignored() {
  FakeCrypto c;
  Session s = makeSession(c, true);
  feedToSecret(s);
  s.onNegotiationPacket(0x4823, fakeTagged(fromHex("00")));
  TEST_ASSERT_EQUAL(0, s.onNegotiationPacket(0x4827, fakeTagged(fromHex("00"))).size());
  TEST_ASSERT_EQUAL(0, s.onNegotiationPacket(0x4822, fakeTagged(fromHex("00"))).size());
}

static void test_unknown_cmd_no_reply() {
  FakeCrypto c;
  Session s = makeSession(c, false);
  TEST_ASSERT_EQUAL(0, s.onNegotiationPacket(0x48ff, fakeTagged(fromHex("00"))).size());
}

static void test_bad_tag_on_4821_no_reply_and_no_secret() {
  FakeCrypto c;
  Session s = makeSession(c, false);
  Bytes pl = fromHex("00a140");
  append(pl, fromHex(vec::V4_DEV_PUB));
  Bytes bad = fakeTagged(pl);
  bad.back() = 0x00;
  auto out = s.onNegotiationPacket(0x4821, bad);
  TEST_ASSERT_EQUAL(0, out.size());
  TEST_ASSERT_FALSE(s.hasSharedSecret());
}

static void test_session_packet_uses_tx_pattern_and_secret() {
  FakeCrypto c;
  Session s = makeSession(c, false);
  feedToSecret(s);
  Bytes pkt = s.buildSessionPacket(0x4100, fromHex(vec::V5_SUBSCRIBE_PLAIN));
  auto p = splitPacket(pkt);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(PATTERN_SESSION_TX.data(), p->pattern.data(), 3);
  TEST_ASSERT_EQUAL_HEX16(0x4100, p->cmd);
  TEST_ASSERT_EQUAL_STRING(vec::V5_SUBSCRIBE_PLAIN, plainOf(pkt).c_str());
  Bytes back;
  TEST_ASSERT_TRUE(s.openSession(p->payload, back));
  TEST_ASSERT_EQUAL_STRING(vec::V5_SUBSCRIBE_PLAIN, toHex(back).c_str());
}

void run_session_tests() {
  RUN_TEST(test_start_is_4001_with_ts);
  RUN_TEST(test_4801_replies_4003);
  RUN_TEST(test_4803_replies_4029);
  RUN_TEST(test_4829_captures_serial_and_replies_4005);
  RUN_TEST(test_4805_sends_64_byte_pubkey);
  RUN_TEST(test_4821_derives_secret_and_sends_4022_with_uuid_in_bind_mode);
  RUN_TEST(test_4821_omits_uuid_when_not_binding);
  RUN_TEST(test_4822_replies_4027_with_uuid);
  RUN_TEST(test_4827_bind_payload);
  RUN_TEST(test_4827_normal_payload);
  RUN_TEST(test_4823_sets_authed_and_updates_serial);
  RUN_TEST(test_repeat_4827_after_auth_ignored);
  RUN_TEST(test_unknown_cmd_no_reply);
  RUN_TEST(test_bad_tag_on_4821_no_reply_and_no_secret);
  RUN_TEST(test_session_packet_uses_tx_pattern_and_secret);
}
