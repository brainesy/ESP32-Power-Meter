#include "store/settings.hpp"

#include <cstdio>
#include <cstring>

#include "esp_log.h"
#include "esp_random.h"
#include "nvs.h"
#include "nvs_flash.h"

namespace store {

static const char* TAG = "settings";
static const char* NS = "solix";

namespace {
bool nvsReady = false;

void ensureNvs() {
  if (nvsReady) return;
  esp_err_t err = nvs_flash_init();
  if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    ESP_ERROR_CHECK(nvs_flash_erase());
    err = nvs_flash_init();
  }
  ESP_ERROR_CHECK(err);
  nvsReady = true;
}

void generateUuid(char out[37]) {
  uint8_t b[16];
  esp_fill_random(b, sizeof(b));
  b[6] = (b[6] & 0x0f) | 0x40;  // version 4
  b[8] = (b[8] & 0x3f) | 0x80;  // variant
  snprintf(out, 37, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", b[0], b[1], b[2],
           b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
}
}  // namespace

Settings loadSettings() {
  ensureNvs();
  Settings s;
  nvs_handle_t h;
  if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) {
    ESP_LOGE(TAG, "nvs_open failed");
    generateUuid(s.clientUuid);
    return s;
  }
  size_t len = sizeof(s.addr);
  s.hasAddr = nvs_get_blob(h, "addr", s.addr, &len) == ESP_OK && len == 6;
  nvs_get_u8(h, "atype", &s.addrType);
  len = sizeof(s.clientUuid);
  if (nvs_get_str(h, "uuid", s.clientUuid, &len) != ESP_OK || strlen(s.clientUuid) != 36) {
    generateUuid(s.clientUuid);
    nvs_set_str(h, "uuid", s.clientUuid);
    nvs_commit(h);
    ESP_LOGI(TAG, "generated new client uuid");
  }
  uint8_t bound = 0;
  nvs_get_u8(h, "bound", &bound);
  s.bound = bound != 0;
  nvs_get_u32(h, "lastunix", &s.lastUnix);
  nvs_close(h);
  return s;
}

void saveSettings(const Settings& s) {
  ensureNvs();
  nvs_handle_t h;
  if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return;
  if (s.hasAddr) {
    nvs_set_blob(h, "addr", s.addr, 6);
    nvs_set_u8(h, "atype", s.addrType);
  }
  nvs_set_str(h, "uuid", s.clientUuid);
  nvs_set_u8(h, "bound", s.bound ? 1 : 0);
  nvs_set_u32(h, "lastunix", s.lastUnix);
  nvs_commit(h);
  nvs_close(h);
}

void clearSettings() {
  ensureNvs();
  nvs_handle_t h;
  if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return;
  nvs_erase_all(h);
  nvs_commit(h);
  nvs_close(h);
  ESP_LOGW(TAG, "settings cleared");
}

bool loadSleepEnabled() {
  ensureNvs();
  uint8_t v = 1;
  nvs_handle_t h;
  if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return true;
  nvs_get_u8(h, "sleep_on", &v);
  nvs_close(h);
  return v != 0;
}

void saveSleepEnabled(bool enabled) {
  ensureNvs();
  nvs_handle_t h;
  if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return;
  nvs_set_u8(h, "sleep_on", enabled ? 1 : 0);
  nvs_commit(h);
  nvs_close(h);
}

bool loadClockNight() {
  ensureNvs();
  uint8_t v = 0;
  nvs_handle_t h;
  if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return false;
  nvs_get_u8(h, "clk_night", &v);
  nvs_close(h);
  return v != 0;
}

void saveClockNight(bool night) {
  ensureNvs();
  nvs_handle_t h;
  if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return;
  nvs_set_u8(h, "clk_night", night ? 1 : 0);
  nvs_commit(h);
  nvs_close(h);
}

bool loadLevelZero(int posture, float& pitch, float& roll) {
  ensureNvs();
  nvs_handle_t h;
  if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return false;
  float v[2];
  size_t n = sizeof(v);
  const bool ok = nvs_get_blob(h, posture ? "lvl_zero1" : "lvl_zero0", v, &n) == ESP_OK && n == sizeof(v);
  nvs_close(h);
  if (ok) {
    pitch = v[0];
    roll = v[1];
  }
  return ok;
}

void saveLevelZero(int posture, float pitch, float roll) {
  ensureNvs();
  nvs_handle_t h;
  if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return;
  const float v[2] = {pitch, roll};
  nvs_set_blob(h, posture ? "lvl_zero1" : "lvl_zero0", v, sizeof(v));
  nvs_commit(h);
  nvs_close(h);
}

SleepStats loadSleepStats() {
  ensureNvs();
  SleepStats st;
  nvs_handle_t h;
  if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return st;
  nvs_get_u32(h, "slp_off", &st.screenOffS);
  nvs_get_u32(h, "slp_chip", &st.chipSleptS);
  nvs_get_u32(h, "slp_wakes", &st.wakes);
  nvs_close(h);
  return st;
}

void saveSleepStats(const SleepStats& st) {
  ensureNvs();
  nvs_handle_t h;
  if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return;
  nvs_set_u32(h, "slp_off", st.screenOffS);
  nvs_set_u32(h, "slp_chip", st.chipSleptS);
  nvs_set_u32(h, "slp_wakes", st.wakes);
  nvs_commit(h);
  nvs_close(h);
}

}  // namespace store
