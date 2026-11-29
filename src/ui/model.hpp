#pragma once
#include <optional>

#include "ble/link_fsm.hpp"
#include "solix/telemetry.hpp"

namespace ui {

// What the screen renders. Built by the link task, consumed by the UI task.
struct Snapshot {
  ble::LinkState link = ble::LinkState::Boot;
  ble::AcCmdState acCmd = ble::AcCmdState::Idle;
  std::optional<solix::Telemetry> t;
  bool backlightDimmed = false;  // screen is off, or has only just woken: ignore touches
};

}  // namespace ui
