#if !defined(HOST_TEST) && !defined(BOARD_WAVESHARE_43)
#include "board/board.hpp"

#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_log.h"

#include "config.hpp"

namespace board {

static const char* TAG = "board";

namespace {
i2c_master_bus_handle_t g_i2c = nullptr;
constexpr ledc_channel_t BL_CHANNEL = LEDC_CHANNEL_0;
constexpr ledc_timer_t BL_TIMER = LEDC_TIMER_0;
constexpr int DRAW_BUF_LINES = 40;
}  // namespace

void backlightOffEarly() {
  // Before the PWM is set up the pin floats, which can light the backlight
  // over whatever happens to be in the panel's memory. Drive it low.
  gpio_config_t bl = {};
  bl.pin_bit_mask = 1ULL << pins::LCD_BACKLIGHT;
  bl.mode = GPIO_MODE_OUTPUT;
  gpio_config(&bl);
  gpio_set_level(static_cast<gpio_num_t>(pins::LCD_BACKLIGHT), 0);
}

void boardInit() {
  // LCD SPI bus (MOSI/SCLK only; GC9A01 is write-only here)
  spi_bus_config_t bus = {};
  bus.mosi_io_num = pins::LCD_MOSI;
  bus.miso_io_num = -1;
  bus.sclk_io_num = pins::LCD_SCLK;
  bus.quadwp_io_num = -1;
  bus.quadhd_io_num = -1;
  bus.max_transfer_sz = 240 * DRAW_BUF_LINES * 2;
  ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));

  // Touch I2C bus
  i2c_master_bus_config_t i2c = {};
  i2c.i2c_port = I2C_NUM_0;
  i2c.sda_io_num = static_cast<gpio_num_t>(pins::TOUCH_SDA);
  i2c.scl_io_num = static_cast<gpio_num_t>(pins::TOUCH_SCL);
  i2c.clk_source = I2C_CLK_SRC_DEFAULT;
  i2c.glitch_ignore_cnt = 7;
  i2c.flags.enable_internal_pullup = true;
  ESP_ERROR_CHECK(i2c_new_master_bus(&i2c, &g_i2c));

  // Backlight PWM
  ledc_timer_config_t t = {};
  t.speed_mode = LEDC_LOW_SPEED_MODE;
  t.duty_resolution = LEDC_TIMER_10_BIT;
  t.timer_num = BL_TIMER;
  t.freq_hz = 5000;
  t.clk_cfg = LEDC_AUTO_CLK;
  ESP_ERROR_CHECK(ledc_timer_config(&t));
  ledc_channel_config_t c = {};
  c.gpio_num = pins::LCD_BACKLIGHT;
  c.speed_mode = LEDC_LOW_SPEED_MODE;
  c.channel = BL_CHANNEL;
  c.timer_sel = BL_TIMER;
  c.duty = 0;
  ESP_ERROR_CHECK(ledc_channel_config(&c));
  setBacklight(0);  // stays dark until displayStart() has drawn the first frame

  // Side button
  gpio_config_t btn = {};
  btn.pin_bit_mask = 1ULL << pins::BUTTON;
  btn.mode = GPIO_MODE_INPUT;
  btn.pull_up_en = GPIO_PULLUP_ENABLE;
  ESP_ERROR_CHECK(gpio_config(&btn));
  ESP_LOGI(TAG, "board init done");
}

void setBacklight(uint8_t percent) {
  if (percent == 0) {
    // Stop the PWM with the pin driven low so it stays dark through light
    // sleep, when the PWM clock is gated.
    ledc_stop(LEDC_LOW_SPEED_MODE, BL_CHANNEL, 0);
    return;
  }
  if (percent > 100) percent = 100;
  const uint32_t duty = (1023u * percent) / 100u;
  ledc_set_duty(LEDC_LOW_SPEED_MODE, BL_CHANNEL, duty);
  ledc_update_duty(LEDC_LOW_SPEED_MODE, BL_CHANNEL);
}

bool buttonPressed() { return gpio_get_level(static_cast<gpio_num_t>(pins::BUTTON)) == 0; }

i2c_master_bus_handle_t i2cBus() { return g_i2c; }

}  // namespace board
#endif
