#if !defined(HOST_TEST) && defined(BOARD_WAVESHARE_43)
// Waveshare ESP32-S3-Touch-LCD-4.3: 800x480 parallel RGB panel. The frame
// buffer lives in PSRAM and the chip refreshes the panel from it continuously.
// LVGL sees a 240x240 display; each change is stretched vertically into the
// middle of the frame buffer (see panel:: in config.hpp).
#include "board/display.hpp"

#include "esp_heap_caps.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "board/board.hpp"
#include "config.hpp"

namespace board {

static const char* TAG = "display";

namespace {
using panel::GAUGE;
using panel::GAUGE_ROWS;
using panel::H_RES;
using panel::V_RES;
constexpr size_t BUF_BYTES = GAUGE * GAUGE * 2;
// The UI's background colour (0x0b0f14) as RGB565, for the rest of the screen.
constexpr uint16_t BACKGROUND = 0x0862;
uint16_t* g_fb = nullptr;

esp_lcd_panel_handle_t g_panel = nullptr;
esp_timer_handle_t g_tickTimer = nullptr;
TaskHandle_t g_uiTask = nullptr;
volatile bool g_uiPaused = false;
lv_display_t* g_disp = nullptr;
SemaphoreHandle_t g_lock = nullptr;

// The panel is created on the second core so the interrupt that feeds it
// pixels does not compete with the Bluetooth controller on the first.
void createPanel(void* done) {
  esp_lcd_rgb_panel_config_t cfg = {};
  cfg.clk_src = LCD_CLK_SRC_DEFAULT;
  cfg.timings.pclk_hz = 16 * 1000 * 1000;
  cfg.timings.h_res = H_RES;
  cfg.timings.v_res = V_RES;
  cfg.timings.hsync_pulse_width = 4;
  cfg.timings.hsync_back_porch = 8;
  cfg.timings.hsync_front_porch = 8;
  cfg.timings.vsync_pulse_width = 4;
  cfg.timings.vsync_back_porch = 8;
  cfg.timings.vsync_front_porch = 8;
  cfg.timings.flags.pclk_active_neg = 1;
  cfg.data_width = 16;
  cfg.bits_per_pixel = 16;
  cfg.num_fbs = 1;
  // The panel is fed from small internal-RAM buffers rather than straight
  // from PSRAM, which is too slow to keep up while Bluetooth is busy.
  cfg.bounce_buffer_size_px = H_RES * 10;
  cfg.dma_burst_size = 64;
  cfg.hsync_gpio_num = pins::LCD_HSYNC;
  cfg.vsync_gpio_num = pins::LCD_VSYNC;
  cfg.de_gpio_num = pins::LCD_DE;
  cfg.pclk_gpio_num = pins::LCD_PCLK;
  cfg.disp_gpio_num = -1;
  for (int i = 0; i < 16; ++i) cfg.data_gpio_nums[i] = pins::LCD_DATA[i];
  cfg.flags.fb_in_psram = 1;
  ESP_ERROR_CHECK(esp_lcd_new_rgb_panel(&cfg, &g_panel));
  ESP_ERROR_CHECK(esp_lcd_panel_reset(g_panel));
  ESP_ERROR_CHECK(esp_lcd_panel_init(g_panel));
  xSemaphoreGive(static_cast<SemaphoreHandle_t>(done));
  vTaskDelete(nullptr);
}

// Blend two RGB565 pixels: w is the weight of b, 0..32.
inline uint16_t mix(uint16_t a, uint16_t b, uint32_t w) {
  // Spread each pixel so the three channels have room to be scaled at once.
  uint32_t x = (a | (static_cast<uint32_t>(a) << 16)) & 0x07e0f81f;
  uint32_t y = (b | (static_cast<uint32_t>(b) << 16)) & 0x07e0f81f;
  x = ((x * (32 - w) + y * w) >> 5) & 0x07e0f81f;
  return static_cast<uint16_t>(x | (x >> 16));
}

// Copies the changed part of the 240x240 picture into the frame buffer,
// stretching 240 rows to 254 by blending neighbouring rows.
void flush(lv_display_t* disp, const lv_area_t* area, uint8_t* px) {
  const uint16_t* src = reinterpret_cast<const uint16_t*>(px);
  // Screen rows that draw on the changed picture rows (with one spare each side).
  int d0 = (area->y1 - 1) * GAUGE_ROWS / GAUGE - 1;
  int d1 = (area->y2 + 1) * GAUGE_ROWS / GAUGE + 1;
  if (d0 < 0) d0 = 0;
  if (d1 > GAUGE_ROWS - 1) d1 = GAUGE_ROWS - 1;
  for (int d = d0; d <= d1; ++d) {
    // Centre of screen row d in picture rows, in 1/32nds.
    int p = ((2 * d + 1) * GAUGE * 32) / (2 * GAUGE_ROWS) - 16;
    if (p < 0) p = 0;
    int s0 = p >> 5;
    const uint32_t w = p & 31;
    if (s0 > GAUGE - 1) s0 = GAUGE - 1;
    const int s1 = s0 < GAUGE - 1 ? s0 + 1 : s0;
    const uint16_t* r0 = src + s0 * GAUGE;
    const uint16_t* r1 = src + s1 * GAUGE;
    uint16_t* out = g_fb + (panel::GAUGE_Y + d) * H_RES + panel::GAUGE_X;
    for (int x = area->x1; x <= area->x2; ++x) out[x] = w ? mix(r0[x], r1[x], w) : r0[x];
  }
  lv_display_flush_ready(disp);
}

void tick(void*) { lv_tick_inc(1); }
}  // namespace

void lvglLock() { xSemaphoreTakeRecursive(g_lock, portMAX_DELAY); }
void lvglUnlock() { xSemaphoreGiveRecursive(g_lock); }
lv_display_t* lvDisplay() { return g_disp; }

void displayInit() {
  g_lock = xSemaphoreCreateRecursiveMutex();

  SemaphoreHandle_t done = xSemaphoreCreateBinary();
  xTaskCreatePinnedToCore(createPanel, "lcd_init", 4096, done, 5, nullptr, 1);
  xSemaphoreTake(done, portMAX_DELAY);
  vSemaphoreDelete(done);

  lv_init();
  void* fb = nullptr;
  ESP_ERROR_CHECK(esp_lcd_rgb_panel_get_frame_buffer(g_panel, 1, &fb));
  g_fb = static_cast<uint16_t*>(fb);
  for (int i = 0; i < H_RES * V_RES; ++i) g_fb[i] = BACKGROUND;

  // LVGL keeps the whole 240x240 picture in this buffer (direct mode), so the
  // stretch can read the rows either side of the part that changed.
  g_disp = lv_display_create(GAUGE, GAUGE);
  void* buf = heap_caps_malloc(BUF_BYTES, MALLOC_CAP_INTERNAL);
  if (!buf) buf = heap_caps_malloc(BUF_BYTES, MALLOC_CAP_SPIRAM);
  if (!buf) {
    ESP_LOGE(TAG, "draw buffer allocation failed");
    abort();
  }
  lv_display_set_buffers(g_disp, buf, nullptr, BUF_BYTES, LV_DISPLAY_RENDER_MODE_DIRECT);
  lv_display_set_color_format(g_disp, LV_COLOR_FORMAT_RGB565);
  lv_display_set_flush_cb(g_disp, flush);

  const esp_timer_create_args_t targs = {.callback = tick, .arg = nullptr, .dispatch_method = ESP_TIMER_TASK,
                                         .name = "lv_tick", .skip_unhandled_events = true};
  ESP_ERROR_CHECK(esp_timer_create(&targs, &g_tickTimer));
  ESP_ERROR_CHECK(esp_timer_start_periodic(g_tickTimer, 1000));
  ESP_LOGI(TAG, "display init done (800x480 RGB)");
}

void displayStart() {
  lvglLock();
  lv_refr_now(g_disp);  // the whole first frame is in the frame buffer before the light comes on
  lvglUnlock();
  vTaskDelay(pdMS_TO_TICKS(50));
  setBacklight(100);
}

// The panel keeps running; only the backlight goes off and LVGL is paused.
void displaySleep(bool asleep) {
  lvglLock();
  if (asleep) {
    setBacklight(0);
    esp_timer_stop(g_tickTimer);
    g_uiPaused = true;
  } else {
    esp_timer_start_periodic(g_tickTimer, 1000);
    lv_obj_invalidate(lv_screen_active());
    g_uiPaused = false;
    if (g_uiTask) xTaskNotifyGive(g_uiTask);
  }
  lvglUnlock();
  if (!asleep) {
    vTaskDelay(pdMS_TO_TICKS(120));  // let the UI task redraw before the light comes on
    setBacklight(100);
  }
}

void uiTask(void*) {
  g_uiTask = xTaskGetCurrentTaskHandle();
  for (;;) {
    if (g_uiPaused) {
      ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
      continue;
    }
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
