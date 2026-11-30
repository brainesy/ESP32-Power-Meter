#pragma once
#ifndef HOST_TEST
#include <functional>

#include "ui/ac_gesture.hpp"
#include "ui/model.hpp"

namespace ui {

struct ScreenCallbacks {
  std::function<void()> onTapRepair;  // user tapped the status line in BoundElsewhere/BindFailed
  std::function<void()> onAcToggle;   // user confirmed an AC toggle
};

// Builds the gauge screen (layout A). Call under the LVGL lock.
void screenCreate(AcGesture& gesture, ScreenCallbacks cb);
// Applies a snapshot; only touches widgets whose content changed. Call under the LVGL lock.
void screenRender(const Snapshot& s, AcGesture& gesture, uint32_t nowMs);

}  // namespace ui
#endif
