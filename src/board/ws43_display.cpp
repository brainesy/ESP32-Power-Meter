#if !defined(HOST_TEST) && defined(BOARD_WAVESHARE_43)
// Waveshare ESP32-S3-Touch-LCD-4.3: 800x480 parallel RGB panel. The frame
// buffer lives in PSRAM and the chip refreshes the panel from it continuously.
// LVGL draws an 846x480 canvas in strips, in internal RAM; each strip is
// squeezed horizontally into the panel's 800 columns (see panel:: in
// config.hpp). Drawing in PSRAM as well would compete with the panel refresh
// for it and make the picture shake during animations.
//
// There are two frame buffers. A redraw goes into the one not being shown and
// the two are swapped between panel refreshes, so a half-finished redraw is
// never on screen (no tearing). Afterwards the hidden buffer is missing what
// that redraw changed; to keep track of that cheaply the screen is split into
// three column zones (left margin, the gauge in the middle, right margin) and
// every redraw covers whole zones of the rows it touches.
#include "board/display.hpp"

#include <cstring>

#include "esp_attr.h"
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
using panel::H_RES;
using panel::UI_H;
using panel::UI_W;
using panel::V_RES;
constexpr int BUF_LINES = 18;  // 30 KB of internal RAM
constexpr size_t BUF_BYTES = UI_W * BUF_LINES * 2;
// Panel columns where each zone starts; the gauge is the middle 454 columns.
constexpr int ZONES = 3;
constexpr int ZONE_START[ZONES + 1] = {0, 173, 627, H_RES};
// The UI's background colour (0x0b0f14) as RGB565, for the rest of the screen.
constexpr uint16_t BACKGROUND = 0x0862;

esp_lcd_panel_handle_t g_panel = nullptr;
uint16_t* g_fbs[2] = {nullptr, nullptr};
uint16_t* g_fb = nullptr;  // the buffer being drawn into; null while the panel is shut down (asleep)
int g_back = 0;            // which of g_fbs that is
// Rows drawn in the redraw in progress, and in the one before it (which the
// buffer now being drawn into has not had yet).
// One bit per zone.
uint8_t g_rowsNow[panel::V_RES], g_rowsBefore[panel::V_RES];
// The canvas columns each zone is drawn from.
int g_zoneFrom[ZONES], g_zoneTo[ZONES];
SemaphoreHandle_t g_frameDone = nullptr;
SemaphoreHandle_t g_redrawn = nullptr;  // given each time a redraw has been swapped in
esp_timer_handle_t g_tickTimer = nullptr;
TaskHandle_t g_uiTask = nullptr;
volatile bool g_uiPaused = false;
lv_display_t* g_disp = nullptr;
SemaphoreHandle_t g_lock = nullptr;

// For each panel column: the canvas column it starts at and how much of the
// next one to blend in (0..31).
uint16_t g_col[H_RES];
uint8_t g_weight[H_RES];

// Blend two RGB565 pixels: w is the weight of b, 0..32.
inline uint16_t mix(uint16_t a, uint16_t b, uint32_t w) {
  // Spread each pixel so the three channels have room to be scaled at once.
  uint32_t x = (a | (static_cast<uint32_t>(a) << 16)) & 0x07e0f81f;
  uint32_t y = (b | (static_cast<uint32_t>(b) << 16)) & 0x07e0f81f;
  x = ((x * (32 - w) + y * w) >> 5) & 0x07e0f81f;
  return static_cast<uint16_t>(x | (x >> 16));
}

// Called by the panel driver each time it finishes sending a frame, which is
// also when it switches to a newly chosen frame buffer.
bool IRAM_ATTR onFrameDone(esp_lcd_panel_handle_t, const esp_lcd_rgb_panel_event_data_t*, void*) {
  BaseType_t woken = pdFALSE;
  xSemaphoreGiveFromISR(g_frameDone, &woken);
  return woken == pdTRUE;
}

// Copies a strip into the hidden frame buffer, squeezing 846 columns into
// 800 by blending neighbouring columns. After the last strip of a redraw the
// buffers are swapped.
void flush(lv_display_t* disp, const lv_area_t* area, uint8_t* px) {
  if (g_fb) {
    // The zones this strip covers (widenToZones makes it whole zones).
    uint8_t zones = 0;
    int d0 = H_RES, d1 = -1;
    for (int z = 0; z < ZONES; ++z) {
      if (g_zoneFrom[z] < area->x1 || g_zoneTo[z] > area->x2) continue;
      zones |= 1u << z;
      if (ZONE_START[z] < d0) d0 = ZONE_START[z];
      if (ZONE_START[z + 1] - 1 > d1) d1 = ZONE_START[z + 1] - 1;
    }
    const int stride = area->x2 - area->x1 + 1;
    const uint16_t* src = reinterpret_cast<const uint16_t*>(px) - area->x1;
    for (int y = area->y1; y <= area->y2; ++y, src += stride) {
      uint16_t* out = g_fb + y * H_RES;
      for (int d = d0; d <= d1; ++d) {
        const int c = g_col[d];
        const uint32_t w = g_weight[d];
        out[d] = w ? mix(src[c], src[c + 1], w) : src[c];
      }
      g_rowsNow[y] |= zones;
    }
    if (lv_display_flush_is_last(disp)) {
      // Bring across what the previous redraw changed and this one did not.
      const uint16_t* shown = g_fbs[1 - g_back];
      for (int y = 0; y < V_RES; ++y) {
        const uint8_t missing = g_rowsBefore[y] & ~g_rowsNow[y];
        for (int z = 0; missing && z < ZONES; ++z) {
          if (!(missing & (1u << z))) continue;
          const int at = y * H_RES + ZONE_START[z];
          memcpy(g_fb + at, shown + at, (ZONE_START[z + 1] - ZONE_START[z]) * 2);
        }
      }
      memcpy(g_rowsBefore, g_rowsNow, sizeof(g_rowsBefore));
      memset(g_rowsNow, 0, sizeof(g_rowsNow));
      // Show this buffer from the next refresh, and wait for the switch
      // before anything is drawn into the other one.
      esp_lcd_panel_draw_bitmap(g_panel, 0, 0, H_RES, V_RES, g_fb);
      xSemaphoreTake(g_frameDone, 0);
      xSemaphoreTake(g_frameDone, pdMS_TO_TICKS(100));
      g_back = 1 - g_back;
      g_fb = g_fbs[g_back];
      xSemaphoreGive(g_redrawn);
    }
  }
  lv_display_flush_ready(disp);
}

// Every redraw is widened to whole zones of the rows it touches.
void widenToZones(lv_event_t* e) {
  auto* area = static_cast<lv_area_t*>(lv_event_get_param(e));
  int from = UI_W, to = -1;
  for (int z = 0; z < ZONES; ++z) {
    if (area->x2 < g_zoneFrom[z] || area->x1 > g_zoneTo[z]) continue;
    if (g_zoneFrom[z] < from) from = g_zoneFrom[z];
    if (g_zoneTo[z] > to) to = g_zoneTo[z];
  }
  if (to < 0) return;
  area->x1 = from;
  area->x2 = to;
}

void tick(void*) { lv_tick_inc(1); }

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
  cfg.num_fbs = 2;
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
  esp_lcd_rgb_panel_event_callbacks_t cbs = {};
  cbs.on_frame_buf_complete = onFrameDone;
  ESP_ERROR_CHECK(esp_lcd_rgb_panel_register_event_callbacks(g_panel, &cbs, nullptr));
  ESP_ERROR_CHECK(esp_lcd_panel_reset(g_panel));
  ESP_ERROR_CHECK(esp_lcd_panel_init(g_panel));
  xSemaphoreGive(static_cast<SemaphoreHandle_t>(done));
  vTaskDelete(nullptr);
}

// Starts the panel showing the background colour everywhere.
void panelStart() {
  SemaphoreHandle_t done = xSemaphoreCreateBinary();
  xTaskCreatePinnedToCore(createPanel, "lcd_init", 4096, done, 5, nullptr, 1);
  xSemaphoreTake(done, portMAX_DELAY);
  vSemaphoreDelete(done);
  void *fb0 = nullptr, *fb1 = nullptr;
  ESP_ERROR_CHECK(esp_lcd_rgb_panel_get_frame_buffer(g_panel, 2, &fb0, &fb1));
  g_fbs[0] = static_cast<uint16_t*>(fb0);
  g_fbs[1] = static_cast<uint16_t*>(fb1);
  for (uint16_t* p : g_fbs)
    for (int i = 0; i < H_RES * V_RES; ++i) p[i] = BACKGROUND;
  memset(g_rowsNow, 0, sizeof(g_rowsNow));
  memset(g_rowsBefore, 0, sizeof(g_rowsBefore));
  // The driver starts out showing the first buffer; draw into the second.
  g_back = 1;
  g_fb = g_fbs[1];
}

// Stops the pixel stream and frees the frame buffer. The panel driver holds
// the chip out of light sleep for as long as it exists.
void panelStop() {
  g_fb = nullptr;
  g_fbs[0] = g_fbs[1] = nullptr;
  esp_lcd_panel_del(g_panel);
  g_panel = nullptr;
}
}  // namespace

void lvglLock() { xSemaphoreTakeRecursive(g_lock, portMAX_DELAY); }
void lvglUnlock() { xSemaphoreGiveRecursive(g_lock); }
lv_display_t* lvDisplay() { return g_disp; }

void displayInit() {
  g_lock = xSemaphoreCreateRecursiveMutex();

  for (int d = 0; d < H_RES; ++d) {
    // Centre of panel column d in canvas columns, in 1/32nds.
    int p = ((2 * d + 1) * UI_W * 32) / (2 * H_RES) - 16;
    if (p < 0) p = 0;
    int c = p >> 5;
    int w = p & 31;
    if (c >= UI_W - 1) {
      c = UI_W - 1;
      w = 0;
    }
    g_col[d] = static_cast<uint16_t>(c);
    g_weight[d] = static_cast<uint8_t>(w);
  }
  for (int z = 0; z < ZONES; ++z) {
    const int last = ZONE_START[z + 1] - 1;
    g_zoneFrom[z] = g_col[ZONE_START[z]];
    g_zoneTo[z] = g_col[last] + (g_weight[last] ? 1 : 0);
  }

  g_frameDone = xSemaphoreCreateBinary();
  g_redrawn = xSemaphoreCreateBinary();
  panelStart();

  lv_init();
  g_disp = lv_display_create(UI_W, UI_H);
  void* buf = heap_caps_malloc(BUF_BYTES, MALLOC_CAP_INTERNAL);
  if (!buf) {
    ESP_LOGE(TAG, "draw buffer allocation failed");
    abort();
  }
  lv_display_set_buffers(g_disp, buf, nullptr, BUF_BYTES, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_add_event_cb(g_disp, widenToZones, LV_EVENT_INVALIDATE_AREA, nullptr);
  lv_display_set_color_format(g_disp, LV_COLOR_FORMAT_RGB565);
  lv_display_set_flush_cb(g_disp, flush);

  const esp_timer_create_args_t targs = {.callback = tick, .arg = nullptr, .dispatch_method = ESP_TIMER_TASK,
                                         .name = "lv_tick", .skip_unhandled_events = true};
  ESP_ERROR_CHECK(esp_timer_create(&targs, &g_tickTimer));
  ESP_ERROR_CHECK(esp_timer_start_periodic(g_tickTimer, 1000));
  ESP_LOGI(TAG, "display init done (800x480 RGB), %u KB internal RAM free",
           static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
}

void displayStart() {
  lvglLock();
  lv_refr_now(g_disp);  // the whole first frame is in the frame buffer before the light comes on
  lvglUnlock();
  vTaskDelay(pdMS_TO_TICKS(50));
  setBacklight(100);
}

void displaySleep(bool asleep) {
  lvglLock();
  if (asleep) {
    setBacklight(0);
    // Stop everything periodic so the chip can stay asleep: the pixel
    // stream, the 1 ms LVGL tick and the UI task loop.
    esp_timer_stop(g_tickTimer);
    g_uiPaused = true;
    panelStop();
  } else {
    panelStart();
    esp_timer_start_periodic(g_tickTimer, 1000);
    lv_obj_invalidate(lv_screen_active());
    xSemaphoreTake(g_redrawn, 0);
    g_uiPaused = false;
    if (g_uiTask) xTaskNotifyGive(g_uiTask);
  }
  lvglUnlock();
  if (!asleep) {
    // The UI task redraws the whole picture (drawing needs its larger
    // stack); the light comes on once that frame is on the panel.
    xSemaphoreTake(g_redrawn, pdMS_TO_TICKS(1000));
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
