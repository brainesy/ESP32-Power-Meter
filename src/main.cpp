#include "esp_log.h"

#include "config.hpp"
#include "solix/crypto_mbedtls.hpp"

static const char* TAG = "main";

extern "C" void app_main() {
  ESP_LOGI(TAG, "solix-gauge boot, build %s %s", __DATE__, __TIME__);
  solix::MbedtlsCrypto crypto;
  solix::cryptoSelftest(crypto);
}
