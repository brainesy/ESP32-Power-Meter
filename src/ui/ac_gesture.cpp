#include "ui/ac_gesture.hpp"

#include "config.hpp"

namespace ui {

void AcGesture::press(uint32_t nowMs, bool screenWasDimmed) {
  if (screenWasDimmed || state_ != AcUi::Idle) return;
  state_ = AcUi::Holding;
  pressMs_ = nowMs;
  holdPercent_ = 0;
}

void AcGesture::release(uint32_t) {
  if (state_ == AcUi::Holding) {
    state_ = AcUi::Idle;
    holdPercent_ = 0;
  }
}

void AcGesture::tick(uint32_t nowMs) {
  switch (state_) {
    case AcUi::Holding: {
      const uint32_t held = nowMs - pressMs_;
      holdPercent_ = static_cast<uint8_t>(held >= timing::AC_LONG_PRESS_MS ? 100 : (held * 100) / timing::AC_LONG_PRESS_MS);
      if (held >= timing::AC_LONG_PRESS_MS) {
        state_ = AcUi::Confirm;
        confirmMs_ = nowMs;
      }
      break;
    }
    case AcUi::Confirm:
      if (nowMs - confirmMs_ >= timing::AC_CONFIRM_TIMEOUT_MS) {
        state_ = AcUi::Idle;
        holdPercent_ = 0;
      }
      break;
    default:
      break;
  }
}

void AcGesture::confirmYes() {
  if (state_ != AcUi::Confirm) return;
  state_ = AcUi::Sending;
  holdPercent_ = 0;
  toggleRequested_ = true;
}

void AcGesture::confirmCancel() {
  if (state_ != AcUi::Confirm) return;
  state_ = AcUi::Idle;
  holdPercent_ = 0;
}

void AcGesture::commandFinished() {
  if (state_ == AcUi::Sending) state_ = AcUi::Idle;
}

bool AcGesture::consumeToggleRequest() {
  const bool r = toggleRequested_;
  toggleRequested_ = false;
  return r;
}

}  // namespace ui
