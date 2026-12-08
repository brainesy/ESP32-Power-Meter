#include "ui/format.hpp"

#include <cstdio>

namespace ui {

using ble::AcCmdState;
using ble::LinkState;
using solix::ChargingStatus;

std::string formatTimeRemaining(std::optional<uint16_t> tenths, ChargingStatus status) {
  if (!tenths || *tenths == 0) return "--";  // keep in step with hasTimeRemaining()
  if (status != ChargingStatus::Discharging && status != ChargingStatus::Charging) return "--";
  const unsigned minutes = *tenths * 6u;
  char buf[32];
  snprintf(buf, sizeof(buf), "%uh %02um", minutes / 60u, minutes % 60u);
  return buf;
}

std::string formatWatts(std::optional<uint16_t> watts) {
  if (!watts) return "-- W";
  return std::to_string(*watts) + " W";
}

RingColor ringColor(const std::optional<solix::Telemetry>& t, bool connected) {
  if (!connected || !t) return RingColor::Grey;
  const int net = static_cast<int>(t->inputW().value_or(0)) - static_cast<int>(t->outputW().value_or(0));
  if (net > 0) return RingColor::Green;
  if (net < 0) return RingColor::Amber;
  return RingColor::Blue;
}

bool hasTimeRemaining(const solix::Telemetry& t) {
  if (!t.timeRemainingTenths || *t.timeRemainingTenths == 0) return false;
  return t.charging == ChargingStatus::Discharging || t.charging == ChargingStatus::Charging;
}

std::string connectingText(LinkState s) {
  switch (s) {
    case LinkState::Boot:
    case LinkState::Scanning:
    case LinkState::Lost:
      return "Searching for S2000";
    case LinkState::Connecting:
      return "Connecting";
    case LinkState::Negotiating:
      return "Securing link";
    case LinkState::Subscribing:
      return "Getting data";
    case LinkState::Off:
      return "S2000 not found";
    case LinkState::BindPrompt:
    case LinkState::BindFailed:
    case LinkState::BoundElsewhere:
    case LinkState::Live:
      return "";
  }
  return "";
}

std::string statusLine(LinkState s) {
  switch (s) {
    case LinkState::Boot:
    case LinkState::Scanning:
    case LinkState::Connecting:
    case LinkState::Negotiating:
    case LinkState::Subscribing:
    case LinkState::Lost:
      return "Searching...";
    case LinkState::BoundElsewhere:
      return "Paired to phone \xE2\x80\xA2 tap to re-pair";
    case LinkState::Off:
      return "S2000 off or out of range";
    case LinkState::BindFailed:
      return "Didn't pair. Tap to retry.";
    case LinkState::BindPrompt:
    case LinkState::Live:
      return "";
  }
  return "";
}

std::string acPillText(std::optional<bool> acOn, AcCmdState cmd) {
  if (cmd == AcCmdState::Sending) return "Sending...";
  if (cmd == AcCmdState::NoResponse) return "No response";
  if (!acOn) return "AC --";
  return *acOn ? "AC ON" : "AC OFF";
}

}  // namespace ui
