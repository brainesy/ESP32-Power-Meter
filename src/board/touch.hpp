#pragma once
#ifndef HOST_TEST
#include "lvgl.h"

namespace board {

// CST816 capacitive touch registered as an LVGL pointer input device.
// Call after displayInit().
void touchInit();
lv_indev_t* lvTouch();

}  // namespace board
#endif
