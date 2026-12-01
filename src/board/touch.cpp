#if !defined(HOST_TEST) && !defined(BOARD_WAVESHARE_43)
#include "board/touch.hpp"

#include "esp_lcd_panel_io.h"
#include "esp_lcd_touch_cst816s.h"
#include "esp_log.h"

#include "board/board.hpp"
#include "config.hpp"

namespace board {

static const char* TAG = "touch";

namespace {
esp_lcd_touch_handle_t g_tp = nullptr;
lv_indev_t* g_indev = nullptr;

void read(lv_indev_t*, lv_indev_data_t* data) {
  esp_lcd_touch_read_data(g_tp);
  esp_lcd_touch_point_data_t pt = {};
  uint8_t n = 0;
  const bool pressed = esp_lcd_touch_get_data(g_tp, &pt, &n, 1) == ESP_OK && n > 0;
  if (pressed) {
    const uint16_t x = pt.x, y = pt.y;
    data->point.x = x;
    data->point.y = y;
    data->state = LV_INDEV_STATE_PRESSED;
    ESP_LOGD(TAG, "touch x=%u y=%u", x, y);
  } else {
    data->state = LV_INDEV_STATE_RELEASED;
  }
}
}  // namespace

lv_indev_t* lvTouch() { return g_indev; }

bool touchPressedNow() {
  if (!g_tp) return false;
  esp_lcd_touch_read_data(g_tp);
  esp_lcd_touch_point_data_t pt = {};
  uint8_t n = 0;
  return esp_lcd_touch_get_data(g_tp, &pt, &n, 1) == ESP_OK && n > 0;
}

void touchInit() {
  esp_lcd_panel_io_handle_t io = nullptr;
  // Values from ESP_LCD_TOUCH_IO_I2C_CST816S_CONFIG(), which is C-only
  // (out-of-order designated initializers).
  esp_lcd_panel_io_i2c_config_t io_cfg = {};
  io_cfg.dev_addr = pins::TOUCH_I2C_ADDR;
  io_cfg.scl_speed_hz = 400 * 1000;
  io_cfg.control_phase_bytes = 1;
  io_cfg.dc_bit_offset = 0;
  io_cfg.lcd_cmd_bits = 8;
  io_cfg.lcd_param_bits = 0;
  io_cfg.flags.disable_control_phase = 1;
  ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c_v2(i2cBus(), &io_cfg, &io));

  esp_lcd_touch_config_t cfg = {};
  cfg.x_max = 240;
  cfg.y_max = 240;
  cfg.rst_gpio_num = static_cast<gpio_num_t>(pins::TOUCH_RST);
  cfg.int_gpio_num = static_cast<gpio_num_t>(pins::TOUCH_INT);
  cfg.levels.reset = 0;
  cfg.levels.interrupt = 0;
  esp_err_t err = esp_lcd_touch_new_i2c_cst816s(io, &cfg, &g_tp);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "cst816 init failed: %s (touch disabled)", esp_err_to_name(err));
    return;
  }
  // Stretch the interrupt pulse from the default ~1 ms to 20 ms (register 0xED,
  // units of 0.1 ms) so a touch reliably wakes the chip from light sleep.
  const uint8_t pulse = 200;
  if (esp_lcd_panel_io_tx_param(io, 0xED, &pulse, 1) != ESP_OK) ESP_LOGW(TAG, "could not set touch INT pulse width");
  // Ask for an interrupt on every touch and state change (register 0xFA:
  // EnTouch | EnChange); some firmware variants only signal gestures by default.
  const uint8_t irqCtl = 0x60;
  if (esp_lcd_panel_io_tx_param(io, 0xFA, &irqCtl, 1) != ESP_OK) ESP_LOGW(TAG, "could not set touch INT mode");
  g_indev = lv_indev_create();
  lv_indev_set_type(g_indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(g_indev, read);
  ESP_LOGI(TAG, "touch init done");
}

}  // namespace board
#endif
