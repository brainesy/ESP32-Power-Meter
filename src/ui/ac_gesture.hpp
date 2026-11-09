#pragma once
#include <cstdint>

namespace ui {

enum class AcUi { Idle, Holding, Confirm, Sending };

// Long-press-then-confirm gesture for the AC pill (spec: AC output control).
// Pure; all time arrives as milliseconds.
class AcGesture {
 public:
  void press(uint32_t nowMs, bool screenWasDimmed);  // a press that only wakes the screen is ignored
  void release(uint32_t nowMs);
  void tick(uint32_t nowMs);
  void confirmYes();
  void confirmCancel();
  void commandFinished();  // link reports AcCmdState::Idle again

  AcUi state() const { return state_; }
  uint8_t holdPercent() const { return holdPercent_; }
  bool consumeToggleRequest();

 private:
  AcUi state_ = AcUi::Idle;
  uint32_t pressMs_ = 0;
  uint32_t confirmMs_ = 0;
  uint8_t holdPercent_ = 0;
  bool toggleRequested_ = false;
};

}  // namespace ui
