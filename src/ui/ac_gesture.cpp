#include "ui/ac_gesture.hpp"

#include "config.hpp"

namespace ui {

void AcGesture::press(uint32_t, bool screenWasDimmed) {
  if (screenWasDimmed) return;
  if (state_ == AcUi::Confirm) confirmPressed_ = true;
  if (state_ != AcUi::Idle) return;
  state_ = AcUi::Pressed;
}

void AcGesture::release(uint32_t nowMs) {
  if (state_ == AcUi::Confirm && confirmPressed_) {
    confirmPressed_ = false;
    confirmYes();
    return;
  }
  if (state_ != AcUi::Pressed) return;
  state_ = AcUi::Confirm;
  confirmMs_ = nowMs;
  confirmPressed_ = false;
}

void AcGesture::pressLost() {
  confirmPressed_ = false;
  if (state_ == AcUi::Pressed) state_ = AcUi::Idle;
}

void AcGesture::tick(uint32_t nowMs) {
  if (state_ == AcUi::Confirm && nowMs - confirmMs_ >= timing::AC_CONFIRM_TIMEOUT_MS) state_ = AcUi::Idle;
}

void AcGesture::confirmYes() {
  if (state_ != AcUi::Confirm) return;
  state_ = AcUi::Sending;
  toggleRequested_ = true;
}

void AcGesture::confirmCancel() {
  if (state_ != AcUi::Confirm) return;
  state_ = AcUi::Idle;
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
