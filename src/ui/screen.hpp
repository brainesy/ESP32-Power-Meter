#pragma once
#ifndef HOST_TEST
#include <functional>

#include "ui/ac_gesture.hpp"
#include "ui/model.hpp"

namespace ui {

struct ScreenCallbacks {
  std::function<void()> onTapRepair;  // user tapped the status line in BoundElsewhere/BindFailed
  std::function<void()> onAcToggle;   // user confirmed an AC toggle
  std::function<void(bool)> onSleepSetting;  // user flipped the Sleep switch on the settings panel
  std::function<void(bool)> onClockNight;    // user flipped the Night switch on the clock screen
};

// Builds the gauge screen (layout A) and the settings panel that a swipe left
// slides in over it (swipe right to go back). Call under the LVGL lock.
// On wide screens it also builds the clock screen, which a swipe left on the
// gauge shows; clockNight is its saved day or night mode.
void screenCreate(AcGesture& gesture, ScreenCallbacks cb, bool sleepEnabled, bool clockNight);
// Applies a snapshot; only touches widgets whose content changed. Call under the LVGL lock.
void screenRender(const Snapshot& s, AcGesture& gesture, uint32_t nowMs);

// True while the clock screen is showing: the gauge must not go to sleep.
// Safe to call from any task.
bool screenKeepsAwake();

}  // namespace ui
#endif
