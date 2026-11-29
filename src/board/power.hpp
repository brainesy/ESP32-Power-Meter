#pragma once
#ifndef HOST_TEST
#include <cstdint>

namespace board {

// Light-sleep support. While the gauge is awake a power-management lock keeps
// the chip out of light sleep; while it is asleep the lock is released and the
// chip sleeps between Bluetooth events and timer ticks.
//
// onWake is called when the touch panel or the side button is activated while
// asleep. It may run in interrupt context: only use ISR-safe calls in it.
using WakeFn = void (*)();
void powerInit(WakeFn onWake);

// Allow / forbid light sleep. Allowing also arms the touch and button wake
// interrupts; they disarm themselves when they fire.
void allowLightSleep(bool allow);

// True once after a GPIO wake that the interrupt may have missed (a touch
// pulse shorter than the wake-up time). Polled by the slow tick as a fallback.
bool consumeMissedWake();

// True while a USB host (a computer) is talking to the chip.
bool usbHostConnected();

// Which interrupt caused the last wake: 1 touch, 2 button, 0 neither (the
// polling fallback found it). Diagnostic.
int consumeWakeSource();

// Running total of time the chip has really spent in light sleep, in
// microseconds. Wraps; subtract two readings to get an interval.
uint32_t chipSleptUs();

}  // namespace board
#endif
