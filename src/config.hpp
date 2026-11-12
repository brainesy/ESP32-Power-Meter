#pragma once
#include <cstdint>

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
constexpr uint32_t BACKLIGHT_DIM_AFTER_MS = 60'000;
constexpr uint8_t BACKLIGHT_DIM_PERCENT = 20;
constexpr uint32_t FACTORY_RESET_HOLD_MS = 5'000;
constexpr uint32_t UI_TICK_MS = 100;
constexpr uint32_t LINK_TICK_MS = 250;
constexpr int GCM_FAILURES_BEFORE_RECONNECT = 3;
}  // namespace timing


// Diagnostics: log every BLE advertisement heard while scanning.
#define LOG_ALL_ADVERTS 0
