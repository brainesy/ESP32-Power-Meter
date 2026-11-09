#include "esp_log.h"

#include "config.hpp"
#include "solix/bytes.hpp"
#include "solix/crypto_mbedtls.hpp"
#include "store/settings.hpp"

static const char* TAG = "main";

extern "C" void app_main() {
  ESP_LOGI(TAG, "solix-gauge boot, build %s %s", __DATE__, __TIME__);
  solix::MbedtlsCrypto crypto;
  solix::cryptoSelftest(crypto);

  store::Settings settings = store::loadSettings();
  ESP_LOGI(TAG, "client uuid %s, bound=%d, addr=%s", settings.clientUuid, settings.bound,
           settings.hasAddr ? solix::toHex(settings.addr, 6).c_str() : "none");
}
