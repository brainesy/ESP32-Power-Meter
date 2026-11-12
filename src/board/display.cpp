#ifndef HOST_TEST
#include "board/display.hpp"

#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_lcd_gc9a01.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "config.hpp"

namespace board {

static const char* TAG = "display";

namespace {
constexpr int H_RES = 240;
constexpr int V_RES = 240;
constexpr int BUF_LINES = 40;
constexpr size_t BUF_BYTES = H_RES * BUF_LINES * 2;

esp_lcd_panel_handle_t g_panel = nullptr;
lv_display_t* g_disp = nullptr;
SemaphoreHandle_t g_lock = nullptr;

bool onColorTransDone(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t*, void* user) {
  lv_display_flush_ready(static_cast<lv_display_t*>(user));
  return false;
}

void flush(lv_display_t* disp, const lv_area_t* area, uint8_t* px) {
  // GC9A01 wants big-endian RGB565; LVGL renders native little-endian.
  lv_draw_sw_rgb565_swap(px, lv_area_get_width(area) * lv_area_get_height(area));
  esp_lcd_panel_draw_bitmap(g_panel, area->x1, area->y1, area->x2 + 1, area->y2 + 1, px);
  (void)disp;
}

void tick(void*) { lv_tick_inc(1); }
}  // namespace

void lvglLock() { xSemaphoreTakeRecursive(g_lock, portMAX_DELAY); }
void lvglUnlock() { xSemaphoreGiveRecursive(g_lock); }
lv_display_t* lvDisplay() { return g_disp; }

void displayInit() {
  g_lock = xSemaphoreCreateRecursiveMutex();

  esp_lcd_panel_io_handle_t io = nullptr;
  esp_lcd_panel_io_spi_config_t io_cfg = {};
  io_cfg.cs_gpio_num = pins::LCD_CS;
  io_cfg.dc_gpio_num = pins::LCD_DC;
  io_cfg.spi_mode = 0;
  io_cfg.pclk_hz = 40 * 1000 * 1000;
  io_cfg.trans_queue_depth = 10;
  io_cfg.lcd_cmd_bits = 8;
  io_cfg.lcd_param_bits = 8;
  ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(SPI2_HOST, &io_cfg, &io));

  esp_lcd_panel_dev_config_t panel_cfg = {};
  panel_cfg.reset_gpio_num = pins::LCD_RST;
  panel_cfg.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_BGR;
  panel_cfg.bits_per_pixel = 16;
  ESP_ERROR_CHECK(esp_lcd_new_panel_gc9a01(io, &panel_cfg, &g_panel));
  ESP_ERROR_CHECK(esp_lcd_panel_reset(g_panel));
  ESP_ERROR_CHECK(esp_lcd_panel_init(g_panel));
  ESP_ERROR_CHECK(esp_lcd_panel_invert_color(g_panel, true));
  // This board's panel is mounted mirrored left-to-right relative to the
  // controller's default scan direction.
  ESP_ERROR_CHECK(esp_lcd_panel_mirror(g_panel, true, false));
  ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(g_panel, true));

  lv_init();
  g_disp = lv_display_create(H_RES, V_RES);
  void* buf1 = heap_caps_malloc(BUF_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  void* buf2 = heap_caps_malloc(BUF_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  if (!buf1 || !buf2) {
    ESP_LOGE(TAG, "draw buffer allocation failed");
    abort();
  }
  lv_display_set_buffers(g_disp, buf1, buf2, BUF_BYTES, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_color_format(g_disp, LV_COLOR_FORMAT_RGB565);
  lv_display_set_flush_cb(g_disp, flush);

  esp_lcd_panel_io_callbacks_t cbs = {};
  cbs.on_color_trans_done = onColorTransDone;
  ESP_ERROR_CHECK(esp_lcd_panel_io_register_event_callbacks(io, &cbs, g_disp));

  const esp_timer_create_args_t targs = {.callback = tick, .arg = nullptr, .dispatch_method = ESP_TIMER_TASK,
                                         .name = "lv_tick", .skip_unhandled_events = true};
  esp_timer_handle_t t;
  ESP_ERROR_CHECK(esp_timer_create(&targs, &t));
  ESP_ERROR_CHECK(esp_timer_start_periodic(t, 1000));
  ESP_LOGI(TAG, "display init done (2x%u byte buffers)", static_cast<unsigned>(BUF_BYTES));
}

void uiTask(void*) {
  for (;;) {
    lvglLock();
    uint32_t wait = lv_timer_handler();
    lvglUnlock();
    if (wait < 5) wait = 5;
    if (wait > 50) wait = 50;
    vTaskDelay(pdMS_TO_TICKS(wait));
  }
}

}  // namespace board
#endif
