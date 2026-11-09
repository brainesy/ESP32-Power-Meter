#pragma once
#include <cstdint>

namespace store {

struct Settings {
  bool hasAddr = false;
  uint8_t addr[6] = {};
  uint8_t addrType = 0;
  char clientUuid[37] = {};  // 36 chars + NUL
  bool bound = false;
};

// Initialises NVS on first call. Generates and persists a random v4 UUID when
// none is stored.
Settings loadSettings();
void saveSettings(const Settings& s);
void clearSettings();

}  // namespace store
