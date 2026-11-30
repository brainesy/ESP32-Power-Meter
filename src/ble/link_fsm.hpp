#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "solix/bytes.hpp"
#include "solix/crypto.hpp"
#include "solix/fragments.hpp"
#include "solix/session.hpp"
#include "solix/telemetry.hpp"

namespace ble {

enum class LinkState {
  Boot, Scanning, Connecting, Negotiating, BindPrompt, BindFailed,
  Subscribing, Live, BoundElsewhere, Lost, Off
};
enum class AcCmdState { Idle, Sending, NoResponse };

const char* linkStateName(LinkState s);

struct LinkInputs {
  bool haveSavedBind = false;
};

struct Event {
  enum Kind { Tick, ScanFound, Connected, Disconnected, Packet, UserTapRepair, UserAcToggle, LowPower };
  Kind kind = Tick;
  solix::Bytes data;   // Packet: raw notification bytes
  bool flag = false;   // LowPower: true when the gauge goes to sleep, false when it wakes
  uint32_t nowMs = 0;
};

struct Action {
  enum Kind { StartScan, StopScan, Connect, Disconnect, Write, SaveBound, ClearBound, Log };
  Kind kind;
  solix::Bytes data;   // Write: packet bytes
  std::string text;    // Log
  Action(Kind k, solix::Bytes d = {}, std::string t = {}) : kind(k), data(std::move(d)), text(std::move(t)) {}
};

// Pure connection lifecycle (spec: Behaviour / Connection lifecycle). All time
// comes in through Event::nowMs; unix time for protocol timestamps through unixNow.
class LinkFsm {
 public:
  LinkFsm(solix::ICrypto& crypto, std::string clientUuid, LinkInputs in, uint32_t (*unixNow)());

  std::vector<Action> handle(const Event& e);

  LinkState state() const { return state_; }
  AcCmdState acState() const { return ac_; }
  const std::optional<solix::Telemetry>& telemetry() const { return telemetry_; }
  uint32_t lastTelemetryMs() const { return lastTelemetryMs_; }
  bool lowPower() const { return lowPower_; }
  bool bindModeNext() const { return forceBind_ || !haveSavedBind_; }

 private:
  solix::ICrypto& crypto_;
  std::string uuid_;
  bool haveSavedBind_;
  bool forceBind_ = false;
  uint32_t (*unixNow_)();

  LinkState state_ = LinkState::Boot;
  AcCmdState ac_ = AcCmdState::Idle;
  std::unique_ptr<solix::Session> session_;
  solix::Reassembler reassembler_;
  std::optional<solix::Telemetry> telemetry_;

  uint32_t stateEnteredMs_ = 0;
  uint32_t scanningSinceMs_ = 0;
  uint32_t lastScanStartMs_ = 0;
  uint32_t scanBackoffMs_ = 0;
  uint32_t negoStartMs_ = 0;
  uint32_t lastNegoMs_ = 0;
  uint32_t lastSubscribeMs_ = 0;
  uint32_t lastTelemetryMs_ = 0;
  int gcmFailures_ = 0;
  bool subscribeRetried_ = false;
  bool lowPower_ = false;
  bool acTarget_ = false;
  uint32_t acSentMs_ = 0;
  uint32_t acNoResponseMs_ = 0;

  void enter(LinkState s, uint32_t now, std::vector<Action>& out);
  void startScanning(LinkState s, uint32_t now, std::vector<Action>& out);
  bool isScanState() const;
  bool isSessionState() const;
  void sendSubscribe(uint32_t now, std::vector<Action>& out);
  void onTick(uint32_t now, std::vector<Action>& out);
  void onPacket(const solix::Bytes& raw, uint32_t now, std::vector<Action>& out);
  void onTelemetry(const solix::Telemetry& t, uint32_t now, std::vector<Action>& out);
  void dropLink(LinkState next, uint32_t now, std::vector<Action>& out);
};

}  // namespace ble
