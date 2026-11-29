#pragma once
#include <cstdint>

#include "config.hpp"

namespace board {

// Side button: a press edge counts as activity (and wakes the screen); holding 5 s is a factory reset.
class ButtonLogic {
 public:
  enum class Out { None, Wake, FactoryReset };
  Out update(bool pressed, uint32_t nowMs) {
    Out out = Out::None;
    if (pressed && !wasPressed_) {
      pressMs_ = nowMs;
      resetFired_ = false;
      out = Out::Wake;
    } else if (pressed && !resetFired_ && nowMs - pressMs_ >= timing::FACTORY_RESET_HOLD_MS) {
      resetFired_ = true;
      out = Out::FactoryReset;
    }
    wasPressed_ = pressed;
    return out;
  }

 private:
  bool wasPressed_ = false;
  bool resetFired_ = false;
  uint32_t pressMs_ = 0;
};

// Decides when the gauge may sleep: SLEEP_AFTER_MS after the last activity.
// While something on screen needs the user (pairing prompt, AC confirm) sleep
// is inhibited and the countdown restarts when it clears.
class SleepPolicy {
 public:
  void activity(uint32_t nowMs) { lastMs_ = nowMs; }
  bool shouldSleep(uint32_t nowMs, bool inhibit) {
    if (inhibit) lastMs_ = nowMs;
    return nowMs - lastMs_ >= timing::SLEEP_AFTER_MS;
  }

 private:
  uint32_t lastMs_ = 0;
};

}  // namespace board
