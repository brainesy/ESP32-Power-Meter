#pragma once
#include <cstdint>

#include "config.hpp"

namespace board {

// Side button: a press edge wakes the screen; holding 5 s is a factory reset.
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

// Backlight: 100 % until BACKLIGHT_DIM_AFTER_MS after the last activity, then dim.
class BacklightPolicy {
 public:
  void activity(uint32_t nowMs) { lastMs_ = nowMs; }
  bool dimmed(uint32_t nowMs) const { return nowMs - lastMs_ >= timing::BACKLIGHT_DIM_AFTER_MS; }
  uint8_t percent(uint32_t nowMs) const { return dimmed(nowMs) ? timing::BACKLIGHT_DIM_PERCENT : 100; }

 private:
  uint32_t lastMs_ = 0;
};

}  // namespace board
