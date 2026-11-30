#pragma once
#include <cstdint>
#include <optional>
#include <string>

#include "ble/link_fsm.hpp"
#include "solix/telemetry.hpp"

namespace ui {

enum class RingColor { Green, Amber, Red, Grey };

// "4h 10m" while discharging (time to empty) or charging (time to full);
// "--" when idle, absent or zero. The screen colours it to tell the two apart.
std::string formatTimeRemaining(std::optional<uint16_t> tenths, solix::ChargingStatus status);
// "318 W" / "— W"
std::string formatWatts(std::optional<uint16_t> watts);
// >=20 Green, 10-19 Amber, <10 Red; Grey when disconnected or unknown
RingColor ringColor(std::optional<uint8_t> soc, bool connected);
// Line shown in place of time remaining when not Live; "" when Live
std::string statusLine(ble::LinkState s);
// Caption for the animated connecting screen, following the link's progress.
// Empty when that screen should not be shown: the gauge is live, or it needs
// the user (pairing prompt, pairing failed, paired to phone).
std::string connectingText(ble::LinkState s);
// True when the S2000 reports more than 0 W in or out. Until it does there is
// no time remaining to show, so the screen hides that line and keeps the
// percentage lower, in the gap.
bool powerFlowing(const solix::Telemetry& t);
// Text inside the AC pill (the power symbol is added by the screen)
std::string acPillText(std::optional<bool> acOn, ble::AcCmdState cmd);

}  // namespace ui
