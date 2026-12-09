#ifndef HOST_TEST
#include "net/clock_sync.hpp"

#include <atomic>
#include <cstdlib>
#include <ctime>
#include <sys/time.h>

#include "esp_log.h"

#if defined(BOARD_WAVESHARE_43) && __has_include("local_config.hpp")
#include "local_config.hpp"
#define HAVE_WIFI_CLOCK 1
#else
#define HAVE_WIFI_CLOCK 0
#endif

namespace net {
namespace {
std::atomic<bool> g_valid{false};
}

bool clockValid() { return g_valid.load(); }

void clockSetLocal(int year, int month, int day, int hour, int minute, int second) {
  struct tm tm = {};
  tm.tm_year = year - 1900;
  tm.tm_mon = month - 1;
  tm.tm_mday = day;
  tm.tm_hour = hour;
  tm.tm_min = minute;
  tm.tm_sec = second;
  tm.tm_isdst = -1;
  const time_t t = mktime(&tm);
  if (t == static_cast<time_t>(-1)) return;
  const struct timeval tv = {t, 0};
  settimeofday(&tv, nullptr);
  g_valid.store(true);
}

// The time zone must be in place before anything sets or shows the time.
static void applyTimeZone() {
#if HAVE_WIFI_CLOCK
  setenv("TZ", CLOCK_TZ, 1);
  tzset();
#endif
}
}  // namespace net

#if HAVE_WIFI_CLOCK
#include <cstring>
#include <string>

#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_netif.h"
#include "esp_sntp.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"

namespace net {

static const char* TAG = "clock";

namespace {
EventGroupHandle_t g_events = nullptr;
constexpr EventBits_t GOT_IP = 1, DROPPED = 2;

constexpr uint32_t RETRY_S[] = {60, 300, 1800};  // after failures, then the last one repeats
constexpr uint32_t RESYNC_S = 6 * 3600;

void onEvent(void*, esp_event_base_t base, int32_t id, void*) {
  if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) xEventGroupSetBits(g_events, GOT_IP);
  if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) xEventGroupSetBits(g_events, DROPPED);
}

// iPhones name their hotspot with a curly apostrophe; treat it as a straight one.
std::string plainApostrophes(const char* s) {
  std::string out;
  for (size_t i = 0; s[i]; ++i) {
    if (static_cast<uint8_t>(s[i]) == 0xe2 && static_cast<uint8_t>(s[i + 1]) == 0x80 &&
        static_cast<uint8_t>(s[i + 2]) == 0x99) {
      out += '\'';
      i += 2;
    } else {
      out += s[i];
    }
  }
  return out;
}

// Looks for the configured network and copies its name as broadcast.
bool findNetwork(uint8_t ssidOut[32]) {
  wifi_scan_config_t scan = {};
  if (esp_wifi_scan_start(&scan, true) != ESP_OK) return false;
  uint16_t n = 20;
  static wifi_ap_record_t aps[20];
  if (esp_wifi_scan_get_ap_records(&n, aps) != ESP_OK) return false;
  const std::string want = plainApostrophes(WIFI_SSID);
  for (uint16_t i = 0; i < n; ++i) {
    if (plainApostrophes(reinterpret_cast<const char*>(aps[i].ssid)) == want) {
      memcpy(ssidOut, aps[i].ssid, 32);
      ESP_LOGI(TAG, "found the network, signal %d dBm", aps[i].rssi);
      return true;
    }
  }
  ESP_LOGW(TAG, "network not found (%u others in range)", n);
  return false;
}

bool timeLooksSet() { return time(nullptr) > 1700000000; }  // after 2023

// One attempt: Wi-Fi on, find the network, join, ask an internet time server.
bool syncOnce() {
  ESP_LOGI(TAG, "syncing the time over Wi-Fi (%u KB internal RAM free)",
           static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
  wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
  esp_err_t err = esp_wifi_init(&init);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Wi-Fi init failed: %s", esp_err_to_name(err));
    return false;
  }
  bool ok = false;
  esp_wifi_set_storage(WIFI_STORAGE_RAM);
  esp_wifi_set_mode(WIFI_MODE_STA);
  if (esp_wifi_start() == ESP_OK) {
    wifi_config_t wc = {};
    if (findNetwork(wc.sta.ssid)) {
      strlcpy(reinterpret_cast<char*>(wc.sta.password), WIFI_PASSWORD, sizeof(wc.sta.password));
      esp_wifi_set_config(WIFI_IF_STA, &wc);
      xEventGroupClearBits(g_events, GOT_IP | DROPPED);
      esp_wifi_connect();
      const EventBits_t bits = xEventGroupWaitBits(g_events, GOT_IP | DROPPED, pdFALSE, pdFALSE, pdMS_TO_TICKS(20000));
      if (bits & GOT_IP) {
        const bool wasSet = timeLooksSet();
        sntp_set_sync_status(SNTP_SYNC_STATUS_RESET);
        esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
        esp_sntp_setservername(0, "pool.ntp.org");
        esp_sntp_init();
        for (int i = 0; i < 150 && !ok; ++i) {
          vTaskDelay(pdMS_TO_TICKS(100));
          ok = sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED || (!wasSet && timeLooksSet());
        }
        esp_sntp_stop();
        if (!ok) ESP_LOGW(TAG, "joined the network but no answer from the time server");
      } else {
        ESP_LOGW(TAG, "could not join the network (%s)", (bits & DROPPED) ? "refused or dropped" : "timed out");
      }
      esp_wifi_disconnect();
    }
    esp_wifi_stop();
  }
  esp_wifi_deinit();
  if (ok) {
    g_valid.store(true);
    time_t now = time(nullptr);
    struct tm tm;
    localtime_r(&now, &tm);
    ESP_LOGI(TAG, "time set: %04d-%02d-%02d %02d:%02d:%02d local", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
             tm.tm_hour, tm.tm_min, tm.tm_sec);
  }
  return ok;
}

void task(void*) {
  g_events = xEventGroupCreate();
  ESP_ERROR_CHECK(esp_netif_init());
  esp_err_t err = esp_event_loop_create_default();
  if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) ESP_ERROR_CHECK(err);
  esp_netif_create_default_wifi_sta();
  esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, onEvent, nullptr);
  esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, onEvent, nullptr);

  vTaskDelay(pdMS_TO_TICKS(3000));  // let the screen and Bluetooth get going first
  size_t failures = 0;
  for (;;) {
    uint32_t waitS;
    if (syncOnce()) {
      failures = 0;
      waitS = RESYNC_S;
    } else {
      const size_t last = sizeof(RETRY_S) / sizeof(RETRY_S[0]) - 1;
      waitS = RETRY_S[failures < last ? failures : last];
      ++failures;
      ESP_LOGI(TAG, "will try again in %lu s", static_cast<unsigned long>(waitS));
    }
    vTaskDelay(pdMS_TO_TICKS(waitS * 1000));
  }
}
}  // namespace

void clockSyncStart() {
  applyTimeZone();
  xTaskCreate(task, "clock", 4608, nullptr, 3, nullptr);
}

}  // namespace net

#else

namespace net {
void clockSyncStart() { applyTimeZone(); }
}  // namespace net

#endif
#endif
