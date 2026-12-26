#if !defined(HOST_TEST) && defined(BOARD_WAVESHARE_AMOLED_241)
// Waveshare ESP32-S3-Touch-AMOLED-2.41: 450x600 RM690B0 AMOLED over QSPI,
// turned on its side to 600x450. The panel keeps its own picture, so only
// what changed is sent.
//
// LVGL draws on a 640x480 canvas held in PSRAM (see panel:: in config.hpp).
// Each changed area is shrunk by 15/16 each way, blending neighbouring
// pixels, into a small buffer and sent to the panel a strip at a time.
#include "board/display.hpp"

#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_sh8601.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "board/board.hpp"
#include "config.hpp"

namespace board {

void amoledPanelReset();

static const char* TAG = "display";

namespace {
using panel::H_RES;
using panel::UI_H;
using panel::UI_W;
using panel::V_RES;
constexpr int STRIP_ROWS = 20;
constexpr size_t STRIP_BYTES = H_RES * STRIP_ROWS * 2;
// Turned on its side, the panel's 16 unused columns become rows.
constexpr int GAP_X = 0, GAP_Y = 16;
// Panel brightness while awake, 0 to 100.
constexpr uint8_t BRIGHTNESS = 60;

esp_lcd_panel_io_handle_t g_io = nullptr;
esp_lcd_panel_handle_t g_panel = nullptr;
uint16_t* g_canvas = nullptr;
uint16_t* g_strip = nullptr;
bool g_panelOn = false;
SemaphoreHandle_t g_sent = nullptr;     // given when a strip has gone out
SemaphoreHandle_t g_redrawn = nullptr;  // given when a whole redraw has gone out
esp_timer_handle_t g_tickTimer = nullptr;
TaskHandle_t g_uiTask = nullptr;
volatile bool g_uiPaused = false;
lv_display_t* g_disp = nullptr;
SemaphoreHandle_t g_lock = nullptr;

// For each panel column / row: the canvas column / row it starts at and how
// much of the next one to blend in (0..31).
uint16_t g_col[H_RES], g_row[V_RES];
uint8_t g_colW[H_RES], g_rowW[V_RES];

// Blend two RGB565 pixels: w is the weight of b, 0..32.
inline uint16_t mix(uint16_t a, uint16_t b, uint32_t w) {
  uint32_t x = (a | (static_cast<uint32_t>(a) << 16)) & 0x07e0f81f;
  uint32_t y = (b | (static_cast<uint32_t>(b) << 16)) & 0x07e0f81f;
  x = ((x * (32 - w) + y * w) >> 5) & 0x07e0f81f;
  return static_cast<uint16_t>(x | (x >> 16));
}

void mapAxis(uint16_t* at, uint8_t* weight, int panelN, int canvasN) {
  for (int d = 0; d < panelN; ++d) {
    // Centre of panel pixel d on the canvas, in 1/32nds.
    int p = ((2 * d + 1) * canvasN * 32) / (2 * panelN) - 16;
    if (p < 0) p = 0;
    int c = p >> 5;
    int w = p & 31;
    if (c >= canvasN - 1) {
      c = canvasN - 1;
      w = 0;
    }
    at[d] = static_cast<uint16_t>(c);
    weight[d] = static_cast<uint8_t>(w);
  }
}

// The panel's commands go out as a 32-bit word: 0x02, then the command.
void command(uint8_t cmd, const uint8_t* data, size_t n) {
  esp_lcd_panel_io_tx_param(g_io, (0x02u << 24) | (static_cast<uint32_t>(cmd) << 8), data, n);
}

bool onStripSent(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t*, void*) {
  BaseType_t woken = pdFALSE;
  xSemaphoreGiveFromISR(g_sent, &woken);
  return woken == pdTRUE;
}

// Sends the part of the panel that a changed area of the canvas lands on.
void flush(lv_display_t* disp, const lv_area_t* area, uint8_t*) {
  if (g_panelOn) {
    // The panel wants areas that start on an even pixel and end on an odd one.
    int x0 = area->x1 * H_RES / UI_W - 1, x1 = (area->x2 * H_RES + UI_W - 1) / UI_W + 1;
    int y0 = area->y1 * V_RES / UI_H - 1, y1 = (area->y2 * V_RES + UI_H - 1) / UI_H + 1;
    x0 = (x0 < 0 ? 0 : x0) & ~1;
    y0 = (y0 < 0 ? 0 : y0) & ~1;
    x1 = (x1 > H_RES - 1 ? H_RES - 1 : x1) | 1;
    y1 = (y1 > V_RES - 1 ? V_RES - 1 : y1) | 1;
    const int w = x1 - x0 + 1;
    const int rowsPerStrip = (static_cast<int>(STRIP_BYTES / 2) / w) & ~1;
    for (int y = y0; y <= y1;) {
      int n = y1 - y + 1;
      if (n > rowsPerStrip) n = rowsPerStrip;
      uint16_t* out = g_strip;
      for (int r = y; r < y + n; ++r) {
        const uint16_t* a = g_canvas + g_row[r] * UI_W;
        const uint32_t wy = g_rowW[r];
        const uint16_t* b = wy ? a + UI_W : a;
        for (int d = x0; d <= x1; ++d) {
          const int c = g_col[d];
          const uint32_t wx = g_colW[d];
          uint16_t px = wx ? mix(a[c], a[c + 1], wx) : a[c];
          if (wy) px = mix(px, wx ? mix(b[c], b[c + 1], wx) : b[c], wy);
          *out++ = static_cast<uint16_t>((px << 8) | (px >> 8));  // the panel takes the high byte first
        }
      }
      xSemaphoreTake(g_sent, 0);
      esp_lcd_panel_draw_bitmap(g_panel, x0, y, x1 + 1, y + n, g_strip);
      xSemaphoreTake(g_sent, pdMS_TO_TICKS(200));
      y += n;
    }
  }
  if (lv_display_flush_is_last(disp)) xSemaphoreGive(g_redrawn);
  lv_display_flush_ready(disp);
}

void tick(void*) { lv_tick_inc(1); }

struct InitCmd {
  uint8_t cmd;
  uint8_t data[4];
  uint8_t n;
  uint16_t delayMs;
};
// From Waveshare's example for this board, plus 0x36 to turn the picture on
// its side. Brightness (0x51) starts at zero.
const InitCmd INIT[] = {
    {0xFE, {0x20}, 1, 0},
    {0x26, {0x0A}, 1, 0},
    {0x24, {0x80}, 1, 0},
    {0xFE, {0x00}, 1, 0},
    {0x3A, {0x55}, 1, 0},
    {0xC2, {0x00}, 1, 10},
    {0x35, {0x00}, 1, 0},
    {0x51, {0x00}, 1, 10},
    {0x11, {0x00}, 0, 80},
    {0x36, {0x30}, 1, 0},
    {0x29, {0x00}, 0, 10},
};
sh8601_lcd_init_cmd_t g_initCmds[sizeof(INIT) / sizeof(INIT[0])];
}  // namespace

void lvglLock() { xSemaphoreTakeRecursive(g_lock, portMAX_DELAY); }
void lvglUnlock() { xSemaphoreGiveRecursive(g_lock); }
lv_display_t* lvDisplay() { return g_disp; }

// Brightness of the whole panel, 0 to 100.
void setBacklight(uint8_t percent) {
  if (!g_io) return;
  const uint8_t level = static_cast<uint8_t>(percent >= 100 ? 255 : percent * 255 / 100);
  lvglLock();
  command(0x51, &level, 1);
  lvglUnlock();
}

void displayInit() {
  g_lock = xSemaphoreCreateRecursiveMutex();
  g_sent = xSemaphoreCreateBinary();
  g_redrawn = xSemaphoreCreateBinary();
  mapAxis(g_col, g_colW, H_RES, UI_W);
  mapAxis(g_row, g_rowW, V_RES, UI_H);

  spi_bus_config_t bus = {};
  bus.sclk_io_num = pins::LCD_SCLK;
  bus.data0_io_num = pins::LCD_D0;
  bus.data1_io_num = pins::LCD_D1;
  bus.data2_io_num = pins::LCD_D2;
  bus.data3_io_num = pins::LCD_D3;
  bus.max_transfer_sz = STRIP_BYTES + 16;
  ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));

  esp_lcd_panel_io_spi_config_t io = {};
  io.cs_gpio_num = pins::LCD_CS;
  io.dc_gpio_num = -1;
  io.spi_mode = 0;
  io.pclk_hz = 40 * 1000 * 1000;
  io.trans_queue_depth = 2;
  io.on_color_trans_done = onStripSent;
  io.lcd_cmd_bits = 32;
  io.lcd_param_bits = 8;
  io.flags.quad_mode = true;
  ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(static_cast<esp_lcd_spi_bus_handle_t>(SPI2_HOST), &io, &g_io));

  for (size_t i = 0; i < sizeof(INIT) / sizeof(INIT[0]); ++i) {
    g_initCmds[i].cmd = INIT[i].cmd;
    g_initCmds[i].data = INIT[i].data;
    g_initCmds[i].data_bytes = INIT[i].n;
    g_initCmds[i].delay_ms = INIT[i].delayMs;
  }
  sh8601_vendor_config_t vendor = {};
  vendor.init_cmds = g_initCmds;
  vendor.init_cmds_size = sizeof(INIT) / sizeof(INIT[0]);
  vendor.flags.use_qspi_interface = 1;
  esp_lcd_panel_dev_config_t cfg = {};
  cfg.reset_gpio_num = GPIO_NUM_NC;  // reset is on the I/O expander
  cfg.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
  cfg.bits_per_pixel = 16;
  cfg.vendor_config = &vendor;
  ESP_ERROR_CHECK(esp_lcd_new_panel_sh8601(g_io, &cfg, &g_panel));
  amoledPanelReset();
  ESP_ERROR_CHECK(esp_lcd_panel_init(g_panel));
  ESP_ERROR_CHECK(esp_lcd_panel_set_gap(g_panel, GAP_X, GAP_Y));
  g_panelOn = true;

  const size_t canvasBytes = UI_W * UI_H * 2;
  g_canvas = static_cast<uint16_t*>(heap_caps_aligned_alloc(64, canvasBytes, MALLOC_CAP_SPIRAM));
  g_strip = static_cast<uint16_t*>(heap_caps_malloc(STRIP_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
  if (!g_canvas || !g_strip) {
    ESP_LOGE(TAG, "display buffer allocation failed");
    abort();
  }
  lv_init();
  g_disp = lv_display_create(UI_W, UI_H);
  lv_display_set_color_format(g_disp, LV_COLOR_FORMAT_RGB565);
  lv_display_set_buffers(g_disp, g_canvas, nullptr, canvasBytes, LV_DISPLAY_RENDER_MODE_DIRECT);
  lv_display_set_flush_cb(g_disp, flush);

  const esp_timer_create_args_t targs = {.callback = tick, .arg = nullptr, .dispatch_method = ESP_TIMER_TASK,
                                         .name = "lv_tick", .skip_unhandled_events = true};
  ESP_ERROR_CHECK(esp_timer_create(&targs, &g_tickTimer));
  ESP_ERROR_CHECK(esp_timer_start_periodic(g_tickTimer, 1000));
  ESP_LOGI(TAG, "display init done (600x450 AMOLED), %u KB internal RAM free",
           static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
}

void displayStart() {
  lvglLock();
  lv_obj_invalidate(lv_screen_active());
  lv_refr_now(g_disp);  // the whole first frame is on the panel before it lights up
  lvglUnlock();
  setBacklight(BRIGHTNESS);
}

void displaySleep(bool asleep) {
  lvglLock();
  if (asleep) {
    command(0x51, (const uint8_t[]){0}, 1);
    command(0x28, nullptr, 0);  // display off
    command(0x10, nullptr, 0);  // panel asleep
    g_panelOn = false;
    // Stop everything periodic so the chip can stay asleep.
    esp_timer_stop(g_tickTimer);
    g_uiPaused = true;
  } else {
    command(0x11, nullptr, 0);
    vTaskDelay(pdMS_TO_TICKS(120));
    command(0x29, nullptr, 0);
    g_panelOn = true;
    esp_timer_start_periodic(g_tickTimer, 1000);
    lv_obj_invalidate(lv_screen_active());
    xSemaphoreTake(g_redrawn, 0);
    g_uiPaused = false;
    if (g_uiTask) xTaskNotifyGive(g_uiTask);
  }
  lvglUnlock();
  if (!asleep) {
    // The UI task redraws the whole picture; it lights up once that is out.
    xSemaphoreTake(g_redrawn, pdMS_TO_TICKS(1000));
    setBacklight(BRIGHTNESS);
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
