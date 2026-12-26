#if !defined(HOST_TEST) && defined(BOARD_WAVESHARE_AMOLED_241)
// Waveshare ESP32-S3-Touch-AMOLED-2.41: FT6336 capacitive touch. It reports
// positions for the panel upright (450x600); the screen is used on its side.
#include "board/touch.hpp"

#include "esp_lcd_panel_io.h"
#include "esp_lcd_touch_ft5x06.h"
#include "esp_log.h"

#include "board/board.hpp"
#include "config.hpp"

namespace board {

void amoledTouchReset();

static const char* TAG = "touch";

namespace {
// How the upright touch position maps onto the screen on its side.
constexpr bool FLIP_X = true, FLIP_Y = false;

esp_lcd_touch_handle_t g_tp = nullptr;
lv_indev_t* g_indev = nullptr;

bool readPoint(uint16_t& x, uint16_t& y) {
  esp_lcd_touch_read_data(g_tp);
  esp_lcd_touch_point_data_t pt = {};
  uint8_t n = 0;
  if (esp_lcd_touch_get_data(g_tp, &pt, &n, 1) != ESP_OK || n == 0) return false;
  int sx = pt.y, sy = pt.x;  // on its side: the long axis runs across
  if (FLIP_X) sx = panel::H_RES - 1 - sx;
  if (FLIP_Y) sy = panel::V_RES - 1 - sy;
  // Panel position to position on LVGL's canvas, which is larger.
  int gx = sx * panel::UI_W / panel::H_RES, gy = sy * panel::UI_H / panel::V_RES;
  gx = gx < 0 ? 0 : (gx > panel::UI_W - 1 ? panel::UI_W - 1 : gx);
  gy = gy < 0 ? 0 : (gy > panel::UI_H - 1 ? panel::UI_H - 1 : gy);
  x = static_cast<uint16_t>(gx);
  y = static_cast<uint16_t>(gy);
  return true;
}

void read(lv_indev_t*, lv_indev_data_t* data) {
  // Between the chip's readings keep the previous state rather than
  // reporting a release.
  static bool pressed = false;
  static uint16_t x = 0, y = 0;
  static uint8_t misses = 0;
  if (readPoint(x, y)) {
    pressed = true;
    misses = 0;
  } else if (pressed && ++misses >= 2) {
    pressed = false;
  }
  data->point.x = x;
  data->point.y = y;
  data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}
}  // namespace

lv_indev_t* lvTouch() { return g_indev; }

bool touchPressedNow() {
  if (!g_tp) return false;
  uint16_t x, y;
  return readPoint(x, y);
}

void touchInit() {
  amoledTouchReset();
  esp_lcd_panel_io_handle_t io = nullptr;
  // Values from ESP_LCD_TOUCH_IO_I2C_FT5x06_CONFIG(), which is C-only.
  esp_lcd_panel_io_i2c_config_t io_cfg = {};
  io_cfg.dev_addr = ESP_LCD_TOUCH_IO_I2C_FT5x06_ADDRESS;
  io_cfg.scl_speed_hz = 400 * 1000;
  io_cfg.control_phase_bytes = 1;
  io_cfg.dc_bit_offset = 0;
  io_cfg.lcd_cmd_bits = 8;
  io_cfg.lcd_param_bits = 0;
  io_cfg.flags.disable_control_phase = 1;
  ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c_v2(i2cBus(), &io_cfg, &io));

  esp_lcd_touch_config_t cfg = {};
  cfg.x_max = 450;
  cfg.y_max = 600;
  cfg.rst_gpio_num = GPIO_NUM_NC;  // reset is on the I/O expander
  cfg.int_gpio_num = GPIO_NUM_NC;  // polled
  esp_err_t err = esp_lcd_touch_new_i2c_ft5x06(io, &cfg, &g_tp);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "ft6336 init failed: %s (touch disabled)", esp_err_to_name(err));
    g_tp = nullptr;
    return;
  }
  g_indev = lv_indev_create();
  lv_indev_set_type(g_indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(g_indev, read);
  ESP_LOGI(TAG, "touch init done");
}

}  // namespace board
#endif
