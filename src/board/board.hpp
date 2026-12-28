#pragma once
#ifndef HOST_TEST
#include <cstdint>

#include "driver/i2c_master.h"

namespace board {

// SPI2 bus for the LCD, I2C master bus for touch, LEDC PWM backlight, button input.
// Call first thing at boot: holds the backlight off until the screen is ready.
void backlightOffEarly();
void boardInit();
void setBacklight(uint8_t percent);  // 0 turns the backlight fully off
bool buttonPressed();  // GPIO 9 is active low
i2c_master_bus_handle_t i2cBus();

#ifdef BOARD_WAVESHARE_AMOLED_241
// The motion sensor, as an accelerometer. motionRead gives the direction of
// up along the chip's own X, Y and Z, in g. Stopped, it draws almost nothing.
bool motionStart();
void motionStop();
bool motionRead(float chip[3]);
#endif

}  // namespace board
#endif
