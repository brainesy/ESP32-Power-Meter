#ifndef HOST_TEST
#include "victron/shunt_link.hpp"

#include <atomic>
#include <cstring>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "mbedtls/aes.h"

#if __has_include("secrets.hpp")
#include "secrets.hpp"
#endif
#ifndef VICTRON_SHUNT_KEY
#define VICTRON_SHUNT_KEY ""
#endif

namespace victron {

static const char* TAG = "shunt";

namespace {
std::atomic<int> g_rssi{0};
constexpr int64_t STALE_AFTER_US = 30 * 1000 * 1000;

portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;
uint8_t g_key[16];
bool g_haveKey = false;
ShuntState g_state = ShuntState::NotSeen;
Reading g_reading;
int64_t g_readingAt = 0;
uint16_t g_lastCounter = 0;
bool g_haveCounter = false;
int64_t g_loggedAt = 0;

int hexDigit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

void setState(ShuntState s) {
  portENTER_CRITICAL(&g_mux);
  g_state = s;
  portEXIT_CRITICAL(&g_mux);
}

// AES-128 in counter mode: the counter block is the advertisement's 16-bit
// counter, low byte first, then zeros; it goes up by one for each block.
void decrypt(uint16_t counter, const uint8_t* in, size_t n, uint8_t* out) {
  mbedtls_aes_context aes;
  mbedtls_aes_init(&aes);
  mbedtls_aes_setkey_enc(&aes, g_key, 128);
  uint32_t c = counter;
  for (size_t at = 0; at < n; at += 16, ++c) {
    uint8_t block[16] = {static_cast<uint8_t>(c), static_cast<uint8_t>(c >> 8), static_cast<uint8_t>(c >> 16)};
    uint8_t stream[16];
    mbedtls_aes_crypt_ecb(&aes, MBEDTLS_AES_ENCRYPT, block, stream);
    for (size_t i = 0; i < 16 && at + i < n; ++i) out[at + i] = in[at + i] ^ stream[i];
  }
  mbedtls_aes_free(&aes);
}
}  // namespace

int shuntRssi() { return g_rssi.load(); }

void shuntInit() {
  const char* hex = VICTRON_SHUNT_KEY;
  g_haveKey = strlen(hex) == 32;
  for (int i = 0; g_haveKey && i < 16; ++i) {
    const int hi = hexDigit(hex[2 * i]), lo = hexDigit(hex[2 * i + 1]);
    if (hi < 0 || lo < 0) g_haveKey = false;
    else g_key[i] = static_cast<uint8_t>((hi << 4) | lo);
  }
  ESP_LOGI(TAG, "SmartShunt encryption key: %s", g_haveKey ? "built in" : "none (see src/secrets.example.hpp)");
}

void shuntOnAdvert(const uint8_t addr[6], int8_t rssi, const uint8_t* mfg, size_t n) {
  Advert a;
  if (!parseAdvert(mfg, n, a) || a.recordType != RECORD_BATTERY_MONITOR) return;
  g_rssi.store(rssi);
  static bool announced = false;
  if (!announced) {
    announced = true;
    ESP_LOGI(TAG, "heard a Victron battery monitor: %02x:%02x:%02x:%02x:%02x:%02x model 0x%04x rssi %d", addr[5],
             addr[4], addr[3], addr[2], addr[1], addr[0], a.model, rssi);
  }
  if (!g_haveKey) {
    setState(ShuntState::NoKey);
    return;
  }
  if (a.keyCheck != g_key[0]) {
    if (g_state != ShuntState::WrongKey) ESP_LOGW(TAG, "the built-in key does not match this shunt");
    setState(ShuntState::WrongKey);
    return;
  }
  // The same broadcast is repeated until the readings change.
  if (g_haveCounter && a.counter == g_lastCounter) {
    portENTER_CRITICAL(&g_mux);
    g_readingAt = esp_timer_get_time();
    g_state = ShuntState::Live;
    portEXIT_CRITICAL(&g_mux);
    return;
  }
  uint8_t plain[32] = {};
  const size_t len = a.cipherLen > sizeof(plain) ? sizeof(plain) : a.cipherLen;
  decrypt(a.counter, a.cipher, len, plain);
  Reading r;
  if (!decodeBatteryMonitor(plain, sizeof(plain), r)) return;
  g_lastCounter = a.counter;
  g_haveCounter = true;
  const int64_t now = esp_timer_get_time();
  portENTER_CRITICAL(&g_mux);
  g_reading = r;
  g_readingAt = now;
  g_state = ShuntState::Live;
  portEXIT_CRITICAL(&g_mux);
  if (g_loggedAt == 0 || now - g_loggedAt > 60 * 1000 * 1000) {
    g_loggedAt = now;
    ESP_LOGI(TAG, "reading: %s, %s, %s, %s, consumed %s, remaining %s", formatSoc(r).c_str(), formatVolts(r).c_str(),
             formatAmps(r).c_str(), formatPower(r).c_str(), formatConsumed(r).c_str(), formatRemaining(r).c_str());
  }
}

ShuntState shuntStatus(Reading& out) {
  const int64_t now = esp_timer_get_time();
  portENTER_CRITICAL(&g_mux);
  if (g_state == ShuntState::Live && now - g_readingAt > STALE_AFTER_US) g_state = ShuntState::Stale;
  const ShuntState s = g_state;
  out = g_reading;
  portEXIT_CRITICAL(&g_mux);
  return s;
}

}  // namespace victron
#endif
