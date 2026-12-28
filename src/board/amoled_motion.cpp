#if !defined(HOST_TEST) && defined(BOARD_WAVESHARE_AMOLED_241)
// The AMOLED board's QMI8658 motion sensor, used as an accelerometer only: it
// says which way is up.
#include "board/board.hpp"

#include "esp_log.h"

namespace board {

static const char* TAG = "motion";

namespace {
constexpr uint16_t QMI8658 = 0x6B;
constexpr uint8_t REG_WHO_AM_I = 0x00, REG_CTRL1 = 0x02, REG_CTRL2 = 0x03, REG_CTRL5 = 0x06, REG_CTRL7 = 0x08;
constexpr uint8_t REG_ACCEL = 0x35;  // X, Y, Z: 16 bits each, low byte first
constexpr uint8_t WHO_AM_I = 0x05;
i2c_master_dev_handle_t g_dev = nullptr;
bool g_running = false;

bool writeReg(uint8_t reg, uint8_t value) {
  const uint8_t msg[2] = {reg, value};
  return i2c_master_transmit(g_dev, msg, 2, 50) == ESP_OK;
}
}  // namespace

bool motionStart() {
  if (g_running) return true;
  if (!g_dev) {
    i2c_device_config_t cfg = {};
    cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    cfg.device_address = QMI8658;
    cfg.scl_speed_hz = 100 * 1000;
    if (i2c_master_bus_add_device(i2cBus(), &cfg, &g_dev) != ESP_OK) {
      g_dev = nullptr;
      return false;
    }
  }
  uint8_t id = 0;
  if (i2c_master_transmit_receive(g_dev, &REG_WHO_AM_I, 1, &id, 1, 50) != ESP_OK || id != WHO_AM_I) {
    ESP_LOGW(TAG, "no QMI8658 motion sensor (id 0x%02x)", id);
    return false;
  }
  // Register address steps on by itself; accelerometer at +/-2 g and 62.5
  // readings a second; gyroscope left off. The chip's own low-pass filter is
  // off: it takes most of a second to settle each time the sensor is switched
  // on, and the caller smooths the readings anyway.
  g_running = writeReg(REG_CTRL1, 0x40) && writeReg(REG_CTRL2, 0x07) && writeReg(REG_CTRL5, 0x00) &&
              writeReg(REG_CTRL7, 0x01);
  if (!g_running) ESP_LOGW(TAG, "could not start the motion sensor");
  return g_running;
}

void motionStop() {
  if (!g_running) return;
  writeReg(REG_CTRL7, 0x00);
  g_running = false;
}

bool motionRead(float chip[3]) {
  if (!g_running) return false;
  uint8_t raw[6];
  if (i2c_master_transmit_receive(g_dev, &REG_ACCEL, 1, raw, 6, 50) != ESP_OK) return false;
  for (int i = 0; i < 3; ++i) {
    chip[i] = static_cast<int16_t>(raw[2 * i] | (raw[2 * i + 1] << 8)) / 16384.0f;  // g
  }
  return true;
}

}  // namespace board
#endif
