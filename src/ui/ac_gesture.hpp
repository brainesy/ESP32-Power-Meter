#pragma once
#include <cstdint>

namespace ui {

enum class AcUi { Idle, Pressed, Confirm, Sending };

// Tap-then-confirm gesture for the AC pill: a first tap makes the pill ask
// ("Turn off?"), and a second tap on it sends the command. The question goes
// away by itself after a few seconds, or when anything else is touched.
// Pure; all time arrives as milliseconds.
class AcGesture {
 public:
  void press(uint32_t nowMs, bool screenWasDimmed);  // a press that only wakes the screen is ignored
  void release(uint32_t nowMs);  // finger lifted on the pill: asks, or if already asking, confirms
  void pressLost();              // finger slid off the pill: no tap
  void tick(uint32_t nowMs);
  void confirmYes();
  void confirmCancel();
  void commandFinished();  // link reports AcCmdState::Idle again

  AcUi state() const { return state_; }
  bool consumeToggleRequest();

 private:
  AcUi state_ = AcUi::Idle;
  uint32_t confirmMs_ = 0;
  bool toggleRequested_ = false;
  bool confirmPressed_ = false;  // the pill is being pressed while it asks
};

}  // namespace ui
