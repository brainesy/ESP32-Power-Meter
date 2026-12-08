#pragma once
#include <cstdint>
#include <optional>
#include <string>

#include "ble/link_fsm.hpp"
#include "solix/telemetry.hpp"

namespace ui {

enum class RingColor { Green, Amber, Blue, Grey };

// "4h 10m" while discharging (time to empty) or charging (time to full);
// "--" when idle, absent or zero. The screen colours it to tell the two apart.
std::string formatTimeRemaining(std::optional<uint16_t> tenths, solix::ChargingStatus status);
// "318 W" / "— W"
std::string formatWatts(std::optional<uint16_t> watts);
// The ring shows which way the battery is going: Green when more power is
// coming in than going out, Amber (the OUT colour) when more is going out,
// Blue when the two are equal. Grey when disconnected or nothing is known yet.
RingColor ringColor(const std::optional<solix::Telemetry>& t, bool connected);
// Line shown in place of time remaining when not Live; "" when Live
std::string statusLine(ble::LinkState s);
// Caption for the animated connecting screen, following the link's progress.
// Empty when that screen should not be shown: the gauge is live, or it needs
// the user (pairing prompt, pairing failed, paired to phone).
std::string connectingText(ble::LinkState s);
// True when there is a time to empty or to full to show. There is none when
// nothing flows, or when what comes in equals what goes out (pass-through);
// the screen then hides that line and keeps the percentage lower, in the gap.
bool hasTimeRemaining(const solix::Telemetry& t);
// Text inside the AC pill (the power symbol is added by the screen)
std::string acPillText(std::optional<bool> acOn, ble::AcCmdState cmd);

}  // namespace ui
