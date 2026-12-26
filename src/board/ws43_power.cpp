#if !defined(HOST_TEST) && defined(BOARD_ESP32S3)
// Both ESP32-S3 boards (Waveshare LCD-4.3 and AMOLED-2.41): light sleep while the screen is off.
// displaySleep() shuts the panel down first (it needs the chip running);
// here a power-management lock keeps the chip awake the rest of the time.
// There is no wake interrupt: the tick polls the touch chip while asleep.
#include "board/power.hpp"

#include <cstdint>
#include <initializer_list>

#include "driver/gpio.h"
#include "driver/usb_serial_jtag.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_pm.h"

#include "config.hpp"

namespace board {

static const char* TAG = "power";

namespace {
esp_pm_lock_handle_t g_awakeLock = nullptr;
bool g_lockHeld = false;
volatile uint32_t g_chipSleptUs = 0;  // wraps after 71 minutes; read as deltas

esp_err_t IRAM_ATTR onExitSleep(int64_t sleptUs, void*) {
  g_chipSleptUs = g_chipSleptUs + static_cast<uint32_t>(sleptUs);
  return ESP_OK;
}
}  // namespace

void powerInit(WakeFn) {
  // Keep the touch / I/O expander bus and the serial console pins working
  // through light sleep; by default ESP-IDF isolates every pin while asleep.
  for (int pin : {pins::TOUCH_SDA, pins::TOUCH_SCL, pins::TOUCH_INT, 43, 44}) {
    gpio_sleep_sel_dis(static_cast<gpio_num_t>(pin));
  }

  ESP_ERROR_CHECK(esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "awake", &g_awakeLock));
  ESP_ERROR_CHECK(esp_pm_lock_acquire(g_awakeLock));
  g_lockHeld = true;

  // No frequency scaling (max == min): only light sleep is wanted.
  esp_pm_config_t pm = {};
  pm.max_freq_mhz = 240;
  pm.min_freq_mhz = 240;
  pm.light_sleep_enable = true;
  ESP_ERROR_CHECK(esp_pm_configure(&pm));

  esp_pm_sleep_cbs_register_config_t cbs = {};
  cbs.exit_cb = onExitSleep;
  ESP_ERROR_CHECK(esp_pm_light_sleep_register_cbs(&cbs));
  ESP_LOGI(TAG, "power management ready (light sleep when the screen is off)");
}

void allowLightSleep(bool allow) {
  if (allow && g_lockHeld) {
    esp_pm_lock_release(g_awakeLock);
    g_lockHeld = false;
  } else if (!allow && !g_lockHeld) {
    esp_pm_lock_acquire(g_awakeLock);
    g_lockHeld = true;
  }
}

bool consumeMissedWake() { return false; }
bool usbHostConnected() { return usb_serial_jtag_is_connected(); }
int consumeWakeSource() { return 0; }
uint32_t chipSleptUs() { return g_chipSleptUs; }

}  // namespace board
#endif
