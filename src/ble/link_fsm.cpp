#include "ble/link_fsm.hpp"

#include <algorithm>
#include <cstdio>

#include "config.hpp"
#include "solix/commands.hpp"
#include "solix/packet.hpp"
#include "solix/tlv.hpp"

namespace ble {

using namespace solix;
using namespace timing;

const char* linkStateName(LinkState s) {
  switch (s) {
    case LinkState::Boot: return "Boot";
    case LinkState::Scanning: return "Scanning";
    case LinkState::Connecting: return "Connecting";
    case LinkState::Negotiating: return "Negotiating";
    case LinkState::BindPrompt: return "BindPrompt";
    case LinkState::BindFailed: return "BindFailed";
    case LinkState::Subscribing: return "Subscribing";
    case LinkState::Live: return "Live";
    case LinkState::BoundElsewhere: return "BoundElsewhere";
    case LinkState::Lost: return "Lost";
    case LinkState::Off: return "Off";
  }
  return "?";
}

LinkFsm::LinkFsm(ICrypto& crypto, std::string clientUuid, LinkInputs in, uint32_t (*unixNow)())
    : crypto_(crypto), uuid_(std::move(clientUuid)), haveSavedBind_(in.haveSavedBind), unixNow_(unixNow) {}

bool LinkFsm::isScanState() const {
  return state_ == LinkState::Scanning || state_ == LinkState::Lost || state_ == LinkState::Off;
}

bool LinkFsm::isSessionState() const {
  return state_ == LinkState::BindPrompt || state_ == LinkState::Subscribing || state_ == LinkState::Live ||
         state_ == LinkState::BoundElsewhere;
}

void LinkFsm::enter(LinkState s, uint32_t now, std::vector<Action>& out) {
  if (s == state_) return;
  state_ = s;
  stateEnteredMs_ = now;
  out.push_back({Action::Log, {}, std::string("state ") + linkStateName(s)});
}

void LinkFsm::startScanning(LinkState s, uint32_t now, std::vector<Action>& out) {
  session_.reset();
  reassembler_.reset();
  gcmFailures_ = 0;
  ac_ = AcCmdState::Idle;
  const bool wasScanning = isScanState();
  enter(s, now, out);
  if (!wasScanning) {
    scanningSinceMs_ = now;
    scanBackoffMs_ = SCAN_BACKOFF_MIN_MS;
  }
  lastScanStartMs_ = now;
  out.push_back({Action::StartScan});
}

void LinkFsm::dropLink(LinkState next, uint32_t now, std::vector<Action>& out) {
  out.push_back({Action::Disconnect});
  startScanning(next, now, out);
}

void LinkFsm::sendSubscribe(uint32_t now, std::vector<Action>& out) {
  out.push_back({Action::Write, session_->buildSessionPacket(CMD_SUBSCRIBE, subscribePayload(unixNow_()))});
  lastSubscribeMs_ = now;
}

std::vector<Action> LinkFsm::handle(const Event& e) {
  std::vector<Action> out;
  const uint32_t now = e.nowMs;
  switch (e.kind) {
    case Event::Tick:
      onTick(now, out);
      break;

    case Event::ScanFound:
      if (isScanState() || state_ == LinkState::BoundElsewhere) {
        out.push_back({Action::StopScan});
        out.push_back({Action::Connect});
        enter(LinkState::Connecting, now, out);
      }
      break;

    case Event::Connected:
      if (state_ == LinkState::Connecting) {
        session_ = std::make_unique<Session>(crypto_, SessionConfig{uuid_, bindModeNext(), "GMT0"}, unixNow_());
        reassembler_.reset();
        gcmFailures_ = 0;
        enter(LinkState::Negotiating, now, out);
        out.push_back({Action::Write, session_->start()});
        negoStartMs_ = lastNegoMs_ = now;
      }
      break;

    case Event::Disconnected:
      if (state_ == LinkState::Live) {
        startScanning(LinkState::Lost, now, out);
      } else if (!isScanState() && state_ != LinkState::Boot && state_ != LinkState::BoundElsewhere) {
        startScanning(LinkState::Scanning, now, out);
      }
      break;

    case Event::Packet:
      onPacket(e.data, now, out);
      break;

    case Event::UserTapRepair:
      if (state_ == LinkState::BoundElsewhere || state_ == LinkState::BindFailed) {
        forceBind_ = true;
        dropLink(LinkState::Scanning, now, out);
      }
      break;

    case Event::LowPower:
      lowPower_ = e.flag;
      if (!lowPower_ && state_ == LinkState::Live) {
        // Waking: the numbers may be up to a poll interval old. Ask for a fresh
        // snapshot and give the link the normal awake timeout to answer.
        lastTelemetryMs_ = now;
        sendSubscribe(now, out);
      }
      break;
    case Event::UserAcToggle:
      if (state_ == LinkState::Live && telemetry_ && telemetry_->acOutputOn && ac_ == AcCmdState::Idle) {
        acTarget_ = !*telemetry_->acOutputOn;
        const Bytes plain = acOutputPayload(acTarget_, unixNow_());
        out.push_back({Action::Log, {}, std::string("tx 4101 (AC ") + (acTarget_ ? "ON" : "OFF") + "): " + toHex(plain)});
        out.push_back({Action::Write, session_->buildSessionPacket(CMD_AC_OUTPUT, plain)});
        ac_ = AcCmdState::Sending;
        acSentMs_ = now;
      }
      break;
  }
  return out;
}

void LinkFsm::onTick(uint32_t now, std::vector<Action>& out) {
  switch (state_) {
    case LinkState::Boot:
      startScanning(LinkState::Scanning, now, out);
      break;

    case LinkState::Scanning:
    case LinkState::Lost:
    case LinkState::Off:
      if (state_ != LinkState::Off && now - scanningSinceMs_ >= OFF_AFTER_SCANNING_MS) {
        enter(LinkState::Off, now, out);
        scanBackoffMs_ = SCAN_BACKOFF_MAX_MS;
      }
      if (now - lastScanStartMs_ >= scanBackoffMs_) {
        lastScanStartMs_ = now;
        scanBackoffMs_ = std::min(scanBackoffMs_ * 2, SCAN_BACKOFF_MAX_MS);
        out.push_back({Action::StartScan});
      }
      break;

    case LinkState::Negotiating:
      if (now - negoStartMs_ >= NEGO_TOTAL_TIMEOUT_MS) {
        out.push_back({Action::Log, {}, "negotiation timed out"});
        dropLink(LinkState::Scanning, now, out);
      } else if (now - lastNegoMs_ >= NEGO_STAGE_TIMEOUT_MS) {
        out.push_back({Action::Write, session_->start()});
        lastNegoMs_ = now;
      }
      break;

    case LinkState::BindPrompt:
      if (now - stateEnteredMs_ >= BIND_WINDOW_MS) {
        enter(LinkState::BindFailed, now, out);
      } else if (now - lastSubscribeMs_ >= BIND_RESUBSCRIBE_MS) {
        sendSubscribe(now, out);
      }
      break;

    case LinkState::Subscribing:
      if (now - stateEnteredMs_ >= BOUND_ELSEWHERE_MS) {
        // The phone app holds the binding. Release the link so the phone can
        // use it, and re-check quietly on a slow cadence.
        out.push_back({Action::Log, {}, "no telemetry after subscribe: bound elsewhere"});
        out.push_back({Action::Disconnect});
        session_.reset();
        enter(LinkState::BoundElsewhere, now, out);
      } else if (!subscribeRetried_ && now - lastSubscribeMs_ >= SUBSCRIBE_RETRY_MS) {
        subscribeRetried_ = true;
        sendSubscribe(now, out);
      }
      break;

    case LinkState::BoundElsewhere:
      if (now - stateEnteredMs_ >= BOUND_ELSEWHERE_RECHECK_MS) {
        stateEnteredMs_ = now;
        lastScanStartMs_ = now;
        scanBackoffMs_ = SCAN_BACKOFF_MAX_MS;
        out.push_back({Action::StartScan});
      }
      break;

    case LinkState::Live:
      if (now - lastTelemetryMs_ >= (lowPower_ ? SLEEP_TELEMETRY_LOSS_MS : TELEMETRY_LOSS_MS)) {
        out.push_back({Action::Log, {}, "telemetry lost"});
        dropLink(LinkState::Lost, now, out);
        break;
      }
      if (now - lastSubscribeMs_ >= (lowPower_ ? SLEEP_POLL_MS : LIVE_POLL_MS)) sendSubscribe(now, out);
      if (ac_ == AcCmdState::Sending && now - acSentMs_ >= AC_RESPONSE_WAIT_MS) {
        ac_ = AcCmdState::NoResponse;
        acNoResponseMs_ = now;
        out.push_back({Action::Log, {}, "ac command: no response"});
      } else if (ac_ == AcCmdState::NoResponse && now - acNoResponseMs_ >= AC_NO_RESPONSE_SHOW_MS) {
        ac_ = AcCmdState::Idle;
      }
      break;

    default:
      break;
  }
}

void LinkFsm::onPacket(const Bytes& raw, uint32_t now, std::vector<Action>& out) {
  auto pkt = splitPacket(raw);
  if (!pkt || !session_) return;

  if (pkt->pattern == PATTERN_NEGOTIATION) {
    if (state_ != LinkState::Negotiating && !isSessionState()) return;
    lastNegoMs_ = now;
    for (auto& reply : session_->onNegotiationPacket(pkt->cmd, pkt->payload)) out.push_back({Action::Write, reply});
    // The authorization replies carry a status byte (00 accepted, 09 waiting for
    // the power button, ...). Log it: it explains most pairing problems.
    if (pkt->cmd == 0x4822 || pkt->cmd == 0x4827 || pkt->cmd == 0x4823) {
      Bytes plain;
      char cmdHex[5];
      snprintf(cmdHex, sizeof(cmdHex), "%04x", pkt->cmd);
      out.push_back({Action::Log, {}, std::string("auth reply ") + cmdHex + ": " +
                                          (session_->openSession(pkt->payload, plain) ? toHex(plain) : "(undecryptable)")});
    }
    if (state_ == LinkState::Negotiating && session_->authed()) {
      out.push_back({Action::Log, {}, "negotiated; device serial " + session_->deviceSerial()});
      enter(session_->bindMode() ? LinkState::BindPrompt : LinkState::Subscribing, now, out);
      subscribeRetried_ = false;
#if DIAG_MODULE_QUERY
      for (uint16_t op : {0x4020, 0x4030, 0x4027, 0x4028}) {
        out.push_back({Action::Write, session_->buildSessionPacket(op, fromHex("a10121"))});
      }
#endif
      sendSubscribe(now, out);
    }
    return;
  }

  const bool sessionPattern = pkt->pattern == PATTERN_SESSION_RX_A || pkt->pattern == PATTERN_SESSION_RX_B;
  // The comms module answers its own (non-telemetry) requests on the pattern
  // they were sent with.
  const bool moduleReply = pkt->pattern == PATTERN_SESSION_TX;
  if ((sessionPattern && !isTelemetryCmd(pkt->cmd)) || moduleReply) {
    // Command responses (e.g. to the AC toggle). Decrypt and log so the owner
    // can follow the AC command from the serial log.
    Bytes plain;
    char cmdHex[5];
    snprintf(cmdHex, sizeof(cmdHex), "%04x", pkt->cmd);
    if (session_->hasSharedSecret() && session_->openSession(pkt->payload, plain)) {
      out.push_back({Action::Log, {}, std::string("rx ") + cmdHex + ": " + toHex(plain)});
    } else {
      out.push_back({Action::Log, {}, std::string("rx ") + cmdHex + ": (undecryptable) " + toHex(pkt->payload)});
    }
    return;
  }
  if (sessionPattern) {
    if (!isSessionState()) return;
    auto body = reassembler_.push(pkt->cmd, pkt->payload);
    if (!body) return;
    Bytes plain;
    if (!session_->openSession(*body, plain)) {
      if (++gcmFailures_ >= GCM_FAILURES_BEFORE_RECONNECT) {
        out.push_back({Action::Log, {}, "session decrypt failed repeatedly"});
        dropLink(state_ == LinkState::Live ? LinkState::Lost : LinkState::Scanning, now, out);
      }
      return;
    }
    gcmFailures_ = 0;
    onTelemetry(decodeTelemetry(parseTlv(plain.data(), plain.size())), now, out);
  }
}

void LinkFsm::onTelemetry(const Telemetry& t, uint32_t now, std::vector<Action>& out) {
  telemetry_ = t;
  lastTelemetryMs_ = now;
  switch (state_) {
    case LinkState::BindPrompt:
      haveSavedBind_ = true;
      forceBind_ = false;
      out.push_back({Action::SaveBound});
      enter(LinkState::Live, now, out);
      break;
    case LinkState::Subscribing:
    case LinkState::BoundElsewhere:
      enter(LinkState::Live, now, out);
      break;
    case LinkState::Live:
      if (ac_ != AcCmdState::Idle && t.acOutputOn && *t.acOutputOn == acTarget_) {
        ac_ = AcCmdState::Idle;
        out.push_back({Action::Log, {}, "ac command confirmed by telemetry"});
      }
      break;
    default:
      break;
  }
}

}  // namespace ble
