#pragma once
#include <cstdint>

#ifdef BOARD_WAVESHARE_43
// Board: Waveshare ESP32-S3-Touch-LCD-4.3 (ESP32-S3-WROOM-1, 800x480 RGB panel,
// GT911 touch, CH422G I/O expander). No user button.
namespace pins {
constexpr int LCD_VSYNC = 3;
constexpr int LCD_HSYNC = 46;
constexpr int LCD_DE = 5;
constexpr int LCD_PCLK = 7;
// RGB565 data lines, least significant first: B3-B7, G2-G7, R3-R7.
constexpr int LCD_DATA[16] = {14, 38, 18, 17, 10, 39, 0, 45, 48, 47, 21, 1, 2, 42, 41, 40};
constexpr int TOUCH_SDA = 8;
constexpr int TOUCH_SCL = 9;
constexpr int TOUCH_INT = 4;
// I/O expander outputs (bit numbers): touch reset, backlight enable, LCD
// reset, SD card chip select, USB/CAN switch (low selects USB).
constexpr int EX_TOUCH_RST = 1;
constexpr int EX_BACKLIGHT = 2;
constexpr int EX_LCD_RST = 3;
constexpr int EX_SD_CS = 4;
}  // namespace pins
// The gauge layout is written for the 240x240 round panel. Here it is drawn at
// twice the size (480x480) to fill the height of the screen.
#define UI_SCALE 2
namespace panel {
constexpr int H_RES = 800, V_RES = 480;
// This panel's pixels are about 6% wider than they are tall (800x480 on 16:9
// glass). LVGL draws on a canvas of square pixels, 846x480, which is squeezed
// into the panel's 800 columns so that circles stay round.
constexpr int UI_W = 846, UI_H = 480;
}  // namespace panel
#elif defined(BOARD_WAVESHARE_AMOLED_241)
// Board: Waveshare ESP32-S3-Touch-AMOLED-2.41, hardware revision 2
// (ESP32-S3R8, 450x600 RM690B0 AMOLED over QSPI, FT6336 touch, TCA9554 I/O
// expander). Used on its side, 600 wide.
namespace pins {
constexpr int LCD_CS = 9;
constexpr int LCD_SCLK = 10;
constexpr int LCD_D0 = 11, LCD_D1 = 12, LCD_D2 = 13, LCD_D3 = 14;
constexpr int LCD_TE = 21;
constexpr int TOUCH_SDA = 47;
constexpr int TOUCH_SCL = 48;
constexpr int TOUCH_INT = 3;
// High keeps the board powered from its battery.
constexpr int BATTERY_HOLD = 16;
// I/O expander outputs (bit numbers): display reset, touch reset.
constexpr int EX_LCD_RST = 0;
constexpr int EX_TOUCH_RST = 1;
}  // namespace pins
// The same double-size layout as the 4.3 inch board, which needs 480 rows.
// LVGL draws on a 640x480 canvas that is shrunk by 15/16 each way to fit the
// panel's 600x450.
#define UI_SCALE 2
namespace panel {
constexpr int H_RES = 600, V_RES = 450;
constexpr int UI_W = 640, UI_H = 480;
}  // namespace panel
#else
// Board: JCZN ESP32-2424S012 (ESP32-C3-MINI-1U, GC9A01 240x240, CST816D touch)
namespace pins {
constexpr int LCD_SCLK = 6;
constexpr int LCD_MOSI = 7;
constexpr int LCD_CS = 10;
constexpr int LCD_DC = 2;
constexpr int LCD_BACKLIGHT = 3;
constexpr int LCD_RST = -1;  // tied to EN on this board
constexpr int TOUCH_SDA = 4;
constexpr int TOUCH_SCL = 5;
constexpr int TOUCH_INT = 0;
constexpr int TOUCH_RST = 1;
constexpr int BUTTON = 9;
constexpr uint8_t TOUCH_I2C_ADDR = 0x15;
}  // namespace pins
#define UI_SCALE 1
#endif

// Timeouts (milliseconds unless stated)
namespace timing {
constexpr uint32_t BIND_WINDOW_MS = 60'000;
constexpr uint32_t BIND_RESUBSCRIBE_MS = 1'000;
constexpr uint32_t BOUND_ELSEWHERE_MS = 5'000;
constexpr uint32_t SUBSCRIBE_RETRY_MS = 2'500;
constexpr uint32_t BOUND_ELSEWHERE_RECHECK_MS = 120'000;
// The S2000 only pushes telemetry when a value changes, so silence is normal.
// While live, re-send the status request on a slow cadence (each one returns a
// full snapshot) and only declare the link lost after several go unanswered.
constexpr uint32_t LIVE_POLL_MS = 5'000;
constexpr uint32_t TELEMETRY_LOSS_MS = 30'000;
constexpr uint32_t OFF_AFTER_SCANNING_MS = 120'000;
constexpr uint32_t SCAN_BACKOFF_MIN_MS = 1'000;
constexpr uint32_t SCAN_BACKOFF_MAX_MS = 30'000;
constexpr uint32_t NEGO_STAGE_TIMEOUT_MS = 15'000;
constexpr uint32_t NEGO_TOTAL_TIMEOUT_MS = 90'000;
constexpr uint32_t AC_CONFIRM_TIMEOUT_MS = 8'000;
constexpr uint32_t AC_RESPONSE_WAIT_MS = 5'000;
constexpr uint32_t AC_NO_RESPONSE_SHOW_MS = 3'000;
// Sleep: this long after the last touch or button press the screen turns off
// and the chip is allowed into light sleep. The Bluetooth link is kept.
constexpr uint32_t SLEEP_AFTER_MS = 30'000;
// Keep the screen on while a computer is attached over USB (a charger does
// not count: it cannot be told apart from a battery). Set to 0 to test the
// 30 s sleep from a laptop.
#define STAY_AWAKE_ON_USB_HOST 1
// After a wake, touches are ignored for this long so the tap that woke the
// screen cannot also press something on it.
constexpr uint32_t WAKE_TOUCH_GRACE_MS = 500;
// While asleep nobody is looking: poll the S2000 rarely and tolerate silence.
constexpr uint32_t SLEEP_POLL_MS = 60'000;
constexpr uint32_t SLEEP_TELEMETRY_LOSS_MS = 200'000;
// While asleep a slow timer polls the touch chip and the button, so waking
// does not depend on the touch interrupt line; every fifth poll also ticks
// the link.
constexpr uint32_t SLEEP_POLL_INPUT_MS = 200;
constexpr uint32_t SLEEP_LINK_TICK_EVERY = 5;
constexpr uint32_t FACTORY_RESET_HOLD_MS = 5'000;
constexpr uint32_t UI_TICK_MS = 100;
constexpr uint32_t LINK_TICK_MS = 250;
constexpr int GCM_FAILURES_BEFORE_RECONNECT = 3;
}  // namespace timing


// Diagnostics: after authorization, ask the S2000's comms module four
// read-only questions (diagnostics, auth state, bind status, firmware
// versions) and log the answers. Never enabled in host tests.
#ifndef HOST_TEST
#define DIAG_MODULE_QUERY 0
#else
#define DIAG_MODULE_QUERY 0
#endif

// Diagnostics: log every packet sent to and received from the S2000 (hex).
#define LOG_BLE_PACKETS 0

// Diagnostics: log every BLE advertisement heard while scanning.
#define LOG_ALL_ADVERTS 0
