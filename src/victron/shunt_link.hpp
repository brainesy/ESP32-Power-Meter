#pragma once
#ifndef HOST_TEST
#include <cstddef>
#include <cstdint>

#include "victron/shunt.hpp"

namespace victron {

enum class ShuntState {
  NotSeen,   // no Victron battery monitor heard yet
  NoKey,     // heard one, but no encryption key has been built in
  WrongKey,  // heard one, but the key does not match it
  Live,      // readings are arriving
  Stale,     // had readings, none for a while
};

// Loads the encryption key built in from secrets.hpp, if there is one.
void shuntInit();
// A Victron advertisement was heard. Called on the Bluetooth task.
void shuntOnAdvert(const uint8_t addr[6], int8_t rssi, const uint8_t* mfg, size_t n);
// The latest state and, when Live or Stale, the latest reading. Any task.
ShuntState shuntStatus(Reading& out);
// Signal strength of the last broadcast heard, in dBm; 0 before any.
int shuntRssi();

}  // namespace victron
#endif
