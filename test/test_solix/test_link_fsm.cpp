#include <unity.h>

#include <string>

#include "../vectors.hpp"
#include "ble/link_fsm.hpp"
#include "config.hpp"
#include "solix/bytes.hpp"
#include "solix/crypto_fake.hpp"
#include "solix/packet.hpp"

using namespace solix;
using namespace ble;

namespace {
uint32_t fixedNow() { return vec::V3_TS_VALUE; }

Bytes tagged(const Bytes& pt) {
  Bytes b = pt;
  b.insert(b.end(), GCM_TAG_LEN, FakeCrypto::TAG_BYTE);
  return b;
}

Bytes negoPkt(uint16_t cmd, const Bytes& plain) { return buildPacket(PATTERN_NEGOTIATION, cmd, tagged(plain)); }

Bytes telemetryPacket(bool acOn) {
  std::string hex = vec::V8_TELEMETRY_PLAIN;
  size_t at = hex.find("a70c0401");
  if (!acOn) hex.replace(at, 8, "a70c0400");
  Bytes body = tagged(fromHex(hex));
  Bytes payload = {0x11};
  append(payload, body);
  return buildPacket(PATTERN_SESSION_RX_A, 0xc421, payload);
}

struct Harness {
  FakeCrypto crypto;
  LinkFsm fsm;
  uint32_t now = 1000;
  std::vector<Action> last;

  explicit Harness(bool savedBind) : fsm(crypto, vec::V6_UUID, LinkInputs{savedBind}, fixedNow) {}

  std::vector<Action>& ev(Event::Kind k, Bytes data = {}) {
    Event e;
    e.kind = k;
    e.data = std::move(data);
    e.nowMs = now;
    last = fsm.handle(e);
    return last;
  }
  std::vector<Action>& tick(uint32_t advanceMs) {
    now += advanceMs;
    return ev(Event::Tick);
  }
  int count(Action::Kind k) const {
    int n = 0;
    for (auto& a : last)
      if (a.kind == k) ++n;
    return n;
  }
  const Action* find(Action::Kind k) const {
    for (auto& a : last)
      if (a.kind == k) return &a;
    return nullptr;
  }
  // Boot -> Scanning -> Connecting -> Negotiating, then full handshake.
  void connectAndNegotiate() {
    ev(Event::Tick);
    ev(Event::ScanFound);
    ev(Event::Connected);
    ev(Event::Packet, negoPkt(0x4801, fromHex("00")));
    ev(Event::Packet, negoPkt(0x4803, fromHex("00")));
    ev(Event::Packet, negoPkt(0x4829, fromHex(vec::V1_INFO_PLAINTEXT)));
    ev(Event::Packet, negoPkt(0x4805, fromHex("00")));
    Bytes pl = fromHex("00a140");
    append(pl, fromHex(vec::V4_DEV_PUB));
    ev(Event::Packet, negoPkt(0x4821, pl));
    ev(Event::Packet, negoPkt(0x4822, fromHex("00")));
    ev(Event::Packet, negoPkt(0x4827, fromHex("00")));
    ev(Event::Packet, negoPkt(0x4823, fromHex("00")));
  }
  uint16_t lastWriteCmd() const {
    const Action* w = nullptr;
    for (auto& a : last)
      if (a.kind == Action::Write) w = &a;
    return w ? splitPacket(w->data)->cmd : 0;
  }
};
}  // namespace

static void test_boot_starts_scan_and_connects_on_found() {
  Harness h(true);
  h.ev(Event::Tick);
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Scanning);
  TEST_ASSERT_EQUAL(1, h.count(Action::StartScan));
  h.ev(Event::ScanFound);
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Connecting);
  TEST_ASSERT_EQUAL(1, h.count(Action::StopScan));
  TEST_ASSERT_EQUAL(1, h.count(Action::Connect));
  h.ev(Event::Connected);
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Negotiating);
  TEST_ASSERT_EQUAL_HEX16(0x4001, h.lastWriteCmd());
}

static void test_first_run_goes_to_bind_prompt() {
  Harness h(false);
  h.connectAndNegotiate();
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::BindPrompt);
  TEST_ASSERT_EQUAL_HEX16(0x4100, h.lastWriteCmd());  // subscribe sent on auth
}

static void test_bind_prompt_resubscribes_every_second() {
  Harness h(false);
  h.connectAndNegotiate();
  h.tick(500);
  TEST_ASSERT_EQUAL(0, h.count(Action::Write));
  h.tick(600);
  TEST_ASSERT_EQUAL_HEX16(0x4100, h.lastWriteCmd());
}

static void test_bind_confirmed_by_telemetry_saves_bound() {
  Harness h(false);
  h.connectAndNegotiate();
  h.ev(Event::Packet, telemetryPacket(true));
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Live);
  TEST_ASSERT_EQUAL(1, h.count(Action::SaveBound));
  TEST_ASSERT_TRUE(h.fsm.telemetry().has_value());
  TEST_ASSERT_EQUAL_UINT8(100, h.fsm.telemetry()->soc.value());
}

static void test_bind_timeout_60s() {
  Harness h(false);
  h.connectAndNegotiate();
  h.tick(timing::BIND_WINDOW_MS - 100);
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::BindPrompt);
  h.tick(200);
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::BindFailed);
}

static void test_bind_failed_tap_retries_in_bind_mode() {
  Harness h(false);
  h.connectAndNegotiate();
  h.tick(timing::BIND_WINDOW_MS + 100);
  h.ev(Event::UserTapRepair);
  TEST_ASSERT_EQUAL(1, h.count(Action::Disconnect));
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Scanning);
}

static void test_saved_bind_subscribes_then_live() {
  Harness h(true);
  h.connectAndNegotiate();
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Subscribing);
  TEST_ASSERT_EQUAL_HEX16(0x4100, h.lastWriteCmd());
  h.ev(Event::Packet, telemetryPacket(true));
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Live);
  TEST_ASSERT_EQUAL(0, h.count(Action::SaveBound));
}

static void test_no_telemetry_5s_after_subscribe_is_bound_elsewhere() {
  Harness h(true);
  h.connectAndNegotiate();
  h.tick(timing::BOUND_ELSEWHERE_MS - 100);
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Subscribing);
  h.tick(200);
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::BoundElsewhere);
  TEST_ASSERT_EQUAL(1, h.count(Action::Disconnect));  // release the link so the phone can use it
}

static void test_subscribe_resent_once_before_bound_elsewhere() {
  Harness h(true);
  h.connectAndNegotiate();
  h.tick(timing::SUBSCRIBE_RETRY_MS - 100);
  TEST_ASSERT_EQUAL(0, h.count(Action::Write));
  h.tick(200);
  TEST_ASSERT_EQUAL_HEX16(0x4100, h.lastWriteCmd());
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Subscribing);
}

static void test_bound_elsewhere_rechecks_after_interval() {
  Harness h(true);
  h.connectAndNegotiate();
  h.tick(timing::BOUND_ELSEWHERE_MS + 100);
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::BoundElsewhere);
  h.tick(timing::BOUND_ELSEWHERE_RECHECK_MS - 200);
  TEST_ASSERT_EQUAL(0, h.count(Action::StartScan));
  h.tick(200);
  TEST_ASSERT_EQUAL(1, h.count(Action::StartScan));
  h.ev(Event::ScanFound);
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Connecting);
  h.ev(Event::Connected);
  TEST_ASSERT_FALSE(h.fsm.bindModeNext());  // a recheck is a normal connect, not a bind
}

static void test_non_telemetry_session_packet_is_logged_decrypted() {
  Harness h(true);
  h.connectAndNegotiate();
  h.ev(Event::Packet, telemetryPacket(true));
  Bytes payload = tagged(fromHex("00a10100"));  // e.g. an ack to 0x4101
  h.ev(Event::Packet, buildPacket(PATTERN_SESSION_RX_A, 0xc101, payload));
  const Action* log = h.find(Action::Log);
  TEST_ASSERT_NOT_NULL(log);
  TEST_ASSERT_EQUAL_STRING("rx c101: 00a10100", log->text.c_str());
}

static void test_ac_toggle_logs_plaintext() {
  Harness h(true);
  h.connectAndNegotiate();
  h.ev(Event::Packet, telemetryPacket(true));
  h.ev(Event::UserAcToggle);
  bool found = false;
  for (auto& a : h.last)
    if (a.kind == Action::Log && a.text == std::string("tx 4101 (AC OFF): ") + vec::V7_AC_OFF_PLAIN) found = true;
  TEST_ASSERT_TRUE_MESSAGE(found, "expected AC plaintext log line");
}

static void test_repair_tap_from_bound_elsewhere_reconnects_in_bind_mode() {
  Harness h(true);
  h.connectAndNegotiate();
  h.tick(timing::BOUND_ELSEWHERE_MS + 100);
  h.ev(Event::UserTapRepair);
  TEST_ASSERT_EQUAL(1, h.count(Action::Disconnect));
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Scanning);
  // Reconnect: negotiate again, must land in BindPrompt (bind mode forced)
  h.ev(Event::ScanFound);
  h.ev(Event::Connected);
  h.ev(Event::Packet, negoPkt(0x4801, fromHex("00")));
  h.ev(Event::Packet, negoPkt(0x4803, fromHex("00")));
  h.ev(Event::Packet, negoPkt(0x4829, fromHex(vec::V1_INFO_PLAINTEXT)));
  h.ev(Event::Packet, negoPkt(0x4805, fromHex("00")));
  Bytes pl = fromHex("00a140");
  append(pl, fromHex(vec::V4_DEV_PUB));
  h.ev(Event::Packet, negoPkt(0x4821, pl));
  h.ev(Event::Packet, negoPkt(0x4822, fromHex("00")));
  h.ev(Event::Packet, negoPkt(0x4827, fromHex("00")));
  h.ev(Event::Packet, negoPkt(0x4823, fromHex("00")));
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::BindPrompt);
}

static void test_live_loss_after_10s() {
  Harness h(true);
  h.connectAndNegotiate();
  h.ev(Event::Packet, telemetryPacket(true));
  h.tick(timing::TELEMETRY_LOSS_MS - 100);
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Live);
  h.tick(200);
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Lost);
  TEST_ASSERT_EQUAL(1, h.count(Action::Disconnect));
  TEST_ASSERT_EQUAL(1, h.count(Action::StartScan));
  TEST_ASSERT_TRUE(h.fsm.telemetry().has_value());  // stale values kept for dimmed display
}

static void test_live_polls_status_while_quiet() {
  Harness h(true);
  h.connectAndNegotiate();
  h.ev(Event::Packet, telemetryPacket(true));
  const int before = h.count(Action::Write);
  h.tick(timing::LIVE_POLL_MS + 100);
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Live);
  TEST_ASSERT_TRUE(h.count(Action::Write) > before);  // status request re-sent
}

static void test_low_power_polls_rarely_and_tolerates_silence() {
  Harness h(true);
  h.connectAndNegotiate();
  h.ev(Event::Packet, telemetryPacket(true));
  Event e;
  e.kind = Event::LowPower;
  e.flag = true;
  e.nowMs = h.now;
  h.fsm.handle(e);
  h.tick(timing::LIVE_POLL_MS + 100);
  TEST_ASSERT_EQUAL(0, h.count(Action::Write));  // no 5 s poll while asleep
  h.tick(timing::TELEMETRY_LOSS_MS);
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Live);  // silence is fine while asleep
  h.tick(timing::SLEEP_POLL_MS);
  TEST_ASSERT_EQUAL(1, h.count(Action::Write));  // the slow poll
  h.tick(timing::SLEEP_TELEMETRY_LOSS_MS);
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Lost);  // but not for ever
}

static void test_wake_requests_snapshot_and_restarts_loss_timer() {
  Harness h(true);
  h.connectAndNegotiate();
  h.ev(Event::Packet, telemetryPacket(true));
  Event e;
  e.kind = Event::LowPower;
  e.flag = true;
  e.nowMs = h.now;
  h.fsm.handle(e);
  h.tick(timing::TELEMETRY_LOSS_MS + 5000);  // asleep longer than the awake loss timeout
  e.flag = false;
  e.nowMs = h.now;
  h.last = h.fsm.handle(e);
  TEST_ASSERT_EQUAL(1, h.count(Action::Write));  // fresh snapshot requested on wake
  h.tick(1000);
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Live);  // not declared lost on waking
}

static void test_live_disconnect_goes_lost_and_found_reconnects() {
  Harness h(true);
  h.connectAndNegotiate();
  h.ev(Event::Packet, telemetryPacket(true));
  h.ev(Event::Disconnected);
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Lost);
  h.ev(Event::ScanFound);
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Connecting);
}

static void test_scan_backoff_doubles_to_30s() {
  Harness h(true);
  h.ev(Event::Tick);  // StartScan at t=1000, next after 1s
  uint32_t expected[] = {1000, 2000, 4000, 8000, 16000, 30000, 30000};
  for (uint32_t gap : expected) {
    h.tick(gap - 100);
    TEST_ASSERT_EQUAL_MESSAGE(0, h.count(Action::StartScan), "scanned too early");
    h.tick(100);
    TEST_ASSERT_EQUAL_MESSAGE(1, h.count(Action::StartScan), "expected rescan");
  }
}

static void test_off_after_120s_scanning() {
  Harness h(true);
  h.ev(Event::Tick);
  h.tick(timing::OFF_AFTER_SCANNING_MS - 100);
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Scanning);
  h.tick(200);
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Off);
  h.ev(Event::ScanFound);
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Connecting);
}

static void test_negotiation_restart_after_15s_and_abort_at_90s() {
  Harness h(true);
  h.ev(Event::Tick);
  h.ev(Event::ScanFound);
  h.ev(Event::Connected);
  h.tick(timing::NEGO_STAGE_TIMEOUT_MS - 100);
  TEST_ASSERT_EQUAL(0, h.count(Action::Write));
  h.tick(200);
  TEST_ASSERT_EQUAL_HEX16(0x4001, h.lastWriteCmd());
  h.tick(timing::NEGO_TOTAL_TIMEOUT_MS);
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Scanning);
  TEST_ASSERT_EQUAL(1, h.count(Action::Disconnect));
}

static void test_three_bad_tags_disconnect() {
  Harness h(true);
  h.connectAndNegotiate();
  h.ev(Event::Packet, telemetryPacket(true));
  Bytes bad = telemetryPacket(true);
  bad[bad.size() - 2] ^= 0x01;  // corrupt last tag byte, then fix checksum
  bad.back() = xorChecksum(bad.data(), bad.size() - 1);
  h.ev(Event::Packet, bad);
  h.ev(Event::Packet, bad);
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Live);
  h.ev(Event::Packet, bad);
  TEST_ASSERT_EQUAL(1, h.count(Action::Disconnect));
  TEST_ASSERT_TRUE(h.fsm.state() == LinkState::Lost);
}

static void test_ac_toggle_sends_4101_and_confirms_from_telemetry() {
  Harness h(true);
  h.connectAndNegotiate();
  h.ev(Event::Packet, telemetryPacket(true));
  h.ev(Event::UserAcToggle);
  TEST_ASSERT_EQUAL_HEX16(0x4101, h.lastWriteCmd());
  TEST_ASSERT_TRUE(h.fsm.acState() == AcCmdState::Sending);
  // payload plaintext must request OFF (current is ON)
  Bytes pl = splitPacket(h.find(Action::Write)->data)->payload;
  Bytes plain(pl.begin(), pl.end() - GCM_TAG_LEN);
  TEST_ASSERT_EQUAL_STRING(vec::V7_AC_OFF_PLAIN, toHex(plain).c_str());
  h.ev(Event::Packet, telemetryPacket(true));  // still on: not confirmed
  TEST_ASSERT_TRUE(h.fsm.acState() == AcCmdState::Sending);
  h.ev(Event::Packet, telemetryPacket(false));
  TEST_ASSERT_TRUE(h.fsm.acState() == AcCmdState::Idle);
}

static void test_ac_toggle_no_response_after_5s_then_idle_3s_later() {
  Harness h(true);
  h.connectAndNegotiate();
  h.ev(Event::Packet, telemetryPacket(true));
  h.ev(Event::UserAcToggle);
  h.tick(timing::AC_RESPONSE_WAIT_MS + 100);
  TEST_ASSERT_TRUE(h.fsm.acState() == AcCmdState::NoResponse);
  h.tick(timing::AC_NO_RESPONSE_SHOW_MS + 100);
  TEST_ASSERT_TRUE(h.fsm.acState() == AcCmdState::Idle);
}

static void test_ac_toggle_ignored_when_not_live() {
  Harness h(true);
  h.connectAndNegotiate();
  h.ev(Event::UserAcToggle);
  TEST_ASSERT_EQUAL(0, h.count(Action::Write));
  TEST_ASSERT_TRUE(h.fsm.acState() == AcCmdState::Idle);
}

static void test_state_change_logs() {
  Harness h(true);
  h.ev(Event::Tick);
  const Action* log = h.find(Action::Log);
  TEST_ASSERT_NOT_NULL(log);
  TEST_ASSERT_EQUAL_STRING("state Scanning", log->text.c_str());
}

void run_link_fsm_tests() {
  RUN_TEST(test_boot_starts_scan_and_connects_on_found);
  RUN_TEST(test_first_run_goes_to_bind_prompt);
  RUN_TEST(test_bind_prompt_resubscribes_every_second);
  RUN_TEST(test_bind_confirmed_by_telemetry_saves_bound);
  RUN_TEST(test_bind_timeout_60s);
  RUN_TEST(test_bind_failed_tap_retries_in_bind_mode);
  RUN_TEST(test_saved_bind_subscribes_then_live);
  RUN_TEST(test_no_telemetry_5s_after_subscribe_is_bound_elsewhere);
  RUN_TEST(test_subscribe_resent_once_before_bound_elsewhere);
  RUN_TEST(test_bound_elsewhere_rechecks_after_interval);
  RUN_TEST(test_non_telemetry_session_packet_is_logged_decrypted);
  RUN_TEST(test_ac_toggle_logs_plaintext);
  RUN_TEST(test_repair_tap_from_bound_elsewhere_reconnects_in_bind_mode);
  RUN_TEST(test_live_loss_after_10s);
  RUN_TEST(test_live_polls_status_while_quiet);
  RUN_TEST(test_low_power_polls_rarely_and_tolerates_silence);
  RUN_TEST(test_wake_requests_snapshot_and_restarts_loss_timer);
  RUN_TEST(test_live_disconnect_goes_lost_and_found_reconnects);
  RUN_TEST(test_scan_backoff_doubles_to_30s);
  RUN_TEST(test_off_after_120s_scanning);
  RUN_TEST(test_negotiation_restart_after_15s_and_abort_at_90s);
  RUN_TEST(test_three_bad_tags_disconnect);
  RUN_TEST(test_ac_toggle_sends_4101_and_confirms_from_telemetry);
  RUN_TEST(test_ac_toggle_no_response_after_5s_then_idle_3s_later);
  RUN_TEST(test_ac_toggle_ignored_when_not_live);
  RUN_TEST(test_state_change_logs);
}
