#if !defined(HOST_TEST) && !defined(BOARD_WAVESHARE_43)
#include "board/power.hpp"

#include <atomic>
#include <cstdint>
#include <initializer_list>

#include "driver/gpio.h"
#include "driver/usb_serial_jtag.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_sleep.h"

#include "config.hpp"

namespace board {

static const char* TAG = "power";

namespace {
WakeFn g_onWake = nullptr;
esp_pm_lock_handle_t g_awakeLock = nullptr;
bool g_lockHeld = false;
std::atomic<bool> g_armed{false};
std::atomic<bool> g_missedWake{false};
std::atomic<int> g_wakeSource{0};
volatile uint32_t g_chipSleptUs = 0;  // wraps after 71 minutes; read as deltas

constexpr gpio_num_t TOUCH_INT_PIN = static_cast<gpio_num_t>(pins::TOUCH_INT);
constexpr gpio_num_t BUTTON_PIN = static_cast<gpio_num_t>(pins::BUTTON);

void IRAM_ATTR disarm() {
  gpio_intr_disable(TOUCH_INT_PIN);
  gpio_intr_disable(BUTTON_PIN);
}

// Both wake lines are active low. The interrupt is level triggered (an edge
// would be missed while the chip sleeps), so it must disarm itself.
void IRAM_ATTR wakeIsr(void* arg) {
  disarm();
  g_wakeSource.store(static_cast<int>(reinterpret_cast<intptr_t>(arg)));
  if (g_armed.exchange(false) && g_onWake) g_onWake();
}

// Runs as the chip leaves light sleep. If a GPIO woke it but the level has
// already gone back high, the level interrupt never fires; remember the wake.
esp_err_t IRAM_ATTR onExitSleep(int64_t sleptUs, void*) {
  g_chipSleptUs = g_chipSleptUs + static_cast<uint32_t>(sleptUs);
  if (g_armed.load() && esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_GPIO) g_missedWake.store(true);
  return ESP_OK;
}
}  // namespace

void powerInit(WakeFn onWake) {
  g_onWake = onWake;

  // Keep every pin's normal configuration during light sleep. By default
  // ESP-IDF isolates pins while asleep, which would float the backlight and
  // the touch reset line and blind the wake inputs.
  for (int pin : {pins::TOUCH_INT, pins::TOUCH_RST, pins::LCD_DC, pins::LCD_BACKLIGHT, pins::TOUCH_SDA,
                  pins::TOUCH_SCL, pins::LCD_SCLK, pins::LCD_MOSI, pins::BUTTON, pins::LCD_CS}) {
    gpio_sleep_sel_dis(static_cast<gpio_num_t>(pin));
  }

  gpio_pullup_en(TOUCH_INT_PIN);
  esp_err_t err = gpio_install_isr_service(0);
  if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) ESP_ERROR_CHECK(err);
  for (gpio_num_t pin : {TOUCH_INT_PIN, BUTTON_PIN}) {
    gpio_intr_disable(pin);
    ESP_ERROR_CHECK(gpio_wakeup_enable(pin, GPIO_INTR_LOW_LEVEL));  // also selects the level interrupt
    ESP_ERROR_CHECK(gpio_isr_handler_add(pin, wakeIsr, reinterpret_cast<void*>(static_cast<intptr_t>(pin == TOUCH_INT_PIN ? 1 : 2))));
    gpio_intr_disable(pin);
  }
  ESP_ERROR_CHECK(esp_sleep_enable_gpio_wakeup());

  ESP_ERROR_CHECK(esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "awake", &g_awakeLock));
  ESP_ERROR_CHECK(esp_pm_lock_acquire(g_awakeLock));
  g_lockHeld = true;

  // No frequency scaling (max == min): only light sleep is wanted, and a
  // changing bus clock would disturb the backlight PWM and the display SPI.
  esp_pm_config_t pm = {};
  pm.max_freq_mhz = 160;
  pm.min_freq_mhz = 160;
  pm.light_sleep_enable = true;
  ESP_ERROR_CHECK(esp_pm_configure(&pm));

  esp_pm_sleep_cbs_register_config_t cbs = {};
  cbs.exit_cb = onExitSleep;
  ESP_ERROR_CHECK(esp_pm_light_sleep_register_cbs(&cbs));
  ESP_LOGI(TAG, "power management ready (light sleep when the screen is off)");
}

void allowLightSleep(bool allow) {
  if (allow) {
    g_missedWake.store(false);
    g_armed.store(true);
    gpio_intr_enable(TOUCH_INT_PIN);
    gpio_intr_enable(BUTTON_PIN);
    if (g_lockHeld) {
      esp_pm_lock_release(g_awakeLock);
      g_lockHeld = false;
    }
  } else {
    g_armed.store(false);
    disarm();
    if (!g_lockHeld) {
      esp_pm_lock_acquire(g_awakeLock);
      g_lockHeld = true;
    }
  }
}

bool consumeMissedWake() { return g_missedWake.exchange(false); }

bool usbHostConnected() { return usb_serial_jtag_is_connected(); }

int consumeWakeSource() { return g_wakeSource.exchange(0); }

uint32_t chipSleptUs() { return g_chipSleptUs; }

}  // namespace board
#endif
