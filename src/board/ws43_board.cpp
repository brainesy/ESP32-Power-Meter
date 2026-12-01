#if !defined(HOST_TEST) && defined(BOARD_WAVESHARE_43)
// Waveshare ESP32-S3-Touch-LCD-4.3: I2C bus, CH422G I/O expander (backlight
// and reset lines). The board has no user button.
#include "board/board.hpp"

#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "config.hpp"

namespace board {

static const char* TAG = "board";

namespace {
i2c_master_bus_handle_t g_i2c = nullptr;
// The CH422G has no registers: each function is its own I2C address.
constexpr uint16_t CH422G_MODE = 0x24, CH422G_OUT = 0x38;
i2c_master_dev_handle_t g_exMode = nullptr, g_exOut = nullptr;
uint8_t g_exBits = 0;

void exWrite(i2c_master_dev_handle_t dev, uint8_t value) {
  const esp_err_t err = i2c_master_transmit(dev, &value, 1, 100);
  if (err != ESP_OK) ESP_LOGE(TAG, "I/O expander write failed: %s", esp_err_to_name(err));
}

void exSet(int bit, bool high) {
  g_exBits = high ? (g_exBits | (1u << bit)) : (g_exBits & ~(1u << bit));
  exWrite(g_exOut, g_exBits);
}

i2c_master_dev_handle_t addDevice(uint16_t addr) {
  i2c_device_config_t cfg = {};
  cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
  cfg.device_address = addr;
  cfg.scl_speed_hz = 100 * 1000;
  i2c_master_dev_handle_t dev = nullptr;
  ESP_ERROR_CHECK(i2c_master_bus_add_device(g_i2c, &cfg, &dev));
  return dev;
}

void busInit() {
  if (g_i2c) return;
  i2c_master_bus_config_t i2c = {};
  i2c.i2c_port = I2C_NUM_0;
  i2c.sda_io_num = static_cast<gpio_num_t>(pins::TOUCH_SDA);
  i2c.scl_io_num = static_cast<gpio_num_t>(pins::TOUCH_SCL);
  i2c.clk_source = I2C_CLK_SRC_DEFAULT;
  i2c.glitch_ignore_cnt = 7;
  i2c.flags.enable_internal_pullup = true;
  ESP_ERROR_CHECK(i2c_new_master_bus(&i2c, &g_i2c));
  g_exMode = addDevice(CH422G_MODE);
  g_exOut = addDevice(CH422G_OUT);
  // All eight lines as outputs. Backlight off, touch held in reset, LCD out
  // of reset, SD card deselected, USB (not CAN) on the USB socket.
  g_exBits = (1u << pins::EX_LCD_RST) | (1u << pins::EX_SD_CS);
  exWrite(g_exMode, 0x01);
  exWrite(g_exOut, g_exBits);
}
}  // namespace

void backlightOffEarly() { busInit(); }

void boardInit() {
  busInit();
  // The touch chip picks its I2C address from the level of its interrupt line
  // as it leaves reset: low selects 0x5D.
  const gpio_num_t intPin = static_cast<gpio_num_t>(pins::TOUCH_INT);
  gpio_config_t io = {};
  io.pin_bit_mask = 1ULL << pins::TOUCH_INT;
  io.mode = GPIO_MODE_OUTPUT;
  gpio_config(&io);
  gpio_set_level(intPin, 0);
  vTaskDelay(pdMS_TO_TICKS(100));
  exSet(pins::EX_TOUCH_RST, true);
  vTaskDelay(pdMS_TO_TICKS(200));
  io.mode = GPIO_MODE_INPUT;
  gpio_config(&io);
  ESP_LOGI(TAG, "board init done (Waveshare ESP32-S3-Touch-LCD-4.3)");
}

// The backlight is only on or off on this board.
void setBacklight(uint8_t percent) { exSet(pins::EX_BACKLIGHT, percent > 0); }

bool buttonPressed() { return false; }

i2c_master_bus_handle_t i2cBus() { return g_i2c; }

}  // namespace board
#endif
