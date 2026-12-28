#pragma once
#include <cstdint>

namespace store {

struct Settings {
  bool hasAddr = false;
  uint8_t addr[6] = {};
  uint8_t addrType = 0;
  char clientUuid[37] = {};  // 36 chars + NUL
  bool bound = false;
  uint32_t lastUnix = 0;  // highest protocol timestamp used so far
};

// Initialises NVS on first call. Generates and persists a random v4 UUID when
// none is stored.
Settings loadSettings();
void saveSettings(const Settings& s);
void clearSettings();

// Diagnostic totals from the last power-up, kept across a power cycle so a run
// on a charger or battery can be read back afterwards over USB.
struct SleepStats {
  uint32_t screenOffS = 0;  // seconds spent with the screen off
  uint32_t chipSleptS = 0;  // of those, seconds the chip was actually in light sleep
  uint32_t wakes = 0;
};
// User setting from the on-screen settings panel: may the gauge sleep after
// SLEEP_AFTER_MS without interaction? On unless the user has switched it off.
// Kept apart from Settings so the UI task can save it without racing the link
// task; a factory reset clears it along with everything else.
bool loadSleepEnabled();
void saveSleepEnabled(bool enabled);

// The clock screen's mode: day (false) or night. Day unless the user chose night.
bool loadClockNight();
void saveClockNight(bool night);

// The levelling screen's zero: the pitch and roll, in degrees, that the board
// read when the user said the van was level. One per posture (0 lying flat,
// 1 standing). False when none has been saved.
bool loadLevelZero(int posture, float& pitch, float& roll);
void saveLevelZero(int posture, float pitch, float roll);

SleepStats loadSleepStats();
void saveSleepStats(const SleepStats& s);

}  // namespace store
