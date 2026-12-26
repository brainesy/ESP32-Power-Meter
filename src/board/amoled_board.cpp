#if !defined(HOST_TEST) && defined(BOARD_WAVESHARE_AMOLED_241)
// Waveshare ESP32-S3-Touch-AMOLED-2.41 (revision 2): I2C bus and the TCA9554
// I/O expander that holds the display and touch reset lines. No button is
// used.
#include "board/board.hpp"

#include <initializer_list>

#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "config.hpp"

namespace board {

static const char* TAG = "board";

namespace {
i2c_master_bus_handle_t g_i2c = nullptr;
constexpr uint16_t TCA9554 = 0x20;
constexpr uint8_t REG_OUTPUT = 0x01, REG_CONFIG = 0x03;
i2c_master_dev_handle_t g_ex = nullptr;
uint8_t g_exBits = 0;

void exWrite(uint8_t reg, uint8_t value) {
  const uint8_t msg[2] = {reg, value};
  const esp_err_t err = i2c_master_transmit(g_ex, msg, 2, 100);
  if (err != ESP_OK) ESP_LOGE(TAG, "I/O expander write failed: %s", esp_err_to_name(err));
}

void exSet(int bit, bool high) {
  g_exBits = high ? (g_exBits | (1u << bit)) : (g_exBits & ~(1u << bit));
  exWrite(REG_OUTPUT, g_exBits);
}

void exPulseReset(int bit) {
  exSet(bit, true);
  vTaskDelay(pdMS_TO_TICKS(100));
  exSet(bit, false);
  vTaskDelay(pdMS_TO_TICKS(100));
  exSet(bit, true);
  vTaskDelay(pdMS_TO_TICKS(200));
}

void busInit() {
  if (g_i2c) return;
  // Stay powered when running from the battery.
  const gpio_num_t hold = static_cast<gpio_num_t>(pins::BATTERY_HOLD);
  gpio_config_t io = {};
  io.pin_bit_mask = 1ULL << pins::BATTERY_HOLD;
  io.mode = GPIO_MODE_OUTPUT;
  gpio_config(&io);
  gpio_set_level(hold, 1);

  i2c_master_bus_config_t i2c = {};
  i2c.i2c_port = I2C_NUM_0;
  i2c.sda_io_num = static_cast<gpio_num_t>(pins::TOUCH_SDA);
  i2c.scl_io_num = static_cast<gpio_num_t>(pins::TOUCH_SCL);
  i2c.clk_source = I2C_CLK_SRC_DEFAULT;
  i2c.glitch_ignore_cnt = 7;
  i2c.flags.enable_internal_pullup = true;
  ESP_ERROR_CHECK(i2c_new_master_bus(&i2c, &g_i2c));
  // What answers on the bus: expander 0x20, touch 0x38, clock chip 0x51,
  // motion sensor 0x6B. The expander missing means this is not a revision 2
  // board, whose pins differ.
  for (uint16_t addr : {0x20, 0x38, 0x51, 0x6A, 0x6B}) {
    ESP_LOGI(TAG, "I2C 0x%02x: %s", addr, i2c_master_probe(g_i2c, addr, 50) == ESP_OK ? "present" : "no answer");
  }
  i2c_device_config_t cfg = {};
  cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
  cfg.device_address = TCA9554;
  cfg.scl_speed_hz = 100 * 1000;
  ESP_ERROR_CHECK(i2c_master_bus_add_device(g_i2c, &cfg, &g_ex));
  // Lines 0 and 1 as outputs, both high (out of reset); the rest inputs.
  g_exBits = (1u << pins::EX_LCD_RST) | (1u << pins::EX_TOUCH_RST);
  exWrite(REG_OUTPUT, g_exBits);
  exWrite(REG_CONFIG, static_cast<uint8_t>(~g_exBits));
}
}  // namespace

// An AMOLED panel is dark until it is told otherwise.
void backlightOffEarly() { busInit(); }

void boardInit() {
  busInit();
  ESP_LOGI(TAG, "board init done (Waveshare ESP32-S3-Touch-AMOLED-2.41)");
}

void amoledPanelReset() { exPulseReset(pins::EX_LCD_RST); }
void amoledTouchReset() { exPulseReset(pins::EX_TOUCH_RST); }

bool buttonPressed() { return false; }

i2c_master_bus_handle_t i2cBus() { return g_i2c; }

}  // namespace board
#endif
