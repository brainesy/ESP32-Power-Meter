#pragma once
#ifndef HOST_TEST
#include "lvgl.h"

namespace board {

// GC9A01 over SPI with an LVGL display using two partial 240x40 buffers.
void displayInit();
lv_display_t* lvDisplay();

// LVGL is not thread safe: hold this lock around any lv_* call from a task
// other than uiTask.
void lvglLock();
void lvglUnlock();

// Draws the first frame, then switches the panel and the backlight on. Call
// once after the UI has been created, so nothing is shown before it is ready.
void displayStart();
// Screen fully off (backlight, panel sleep, LVGL paused) or back on. Blocks for
// about 120 ms when waking. Call from a task, not from an interrupt.
void displaySleep(bool asleep);
// FreeRTOS task body: runs lv_timer_handler under the lock.
void uiTask(void*);

}  // namespace board
#endif
