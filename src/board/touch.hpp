#pragma once
#ifndef HOST_TEST
#include "lvgl.h"

namespace board {

// CST816 capacitive touch registered as an LVGL pointer input device.
// Call after displayInit().
void touchInit();
lv_indev_t* lvTouch();
// Reads the touch chip directly. Only for use while LVGL is paused (asleep),
// when nothing else is talking to it.
bool touchPressedNow();

}  // namespace board
#endif
