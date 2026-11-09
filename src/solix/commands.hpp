#pragma once
#include <cstdint>

#include "solix/bytes.hpp"

namespace solix {

// Session command codes (SolixBLE devices/as220.py and c1000g2.py).
constexpr uint16_t CMD_SUBSCRIBE = 0x4100;
// UNVERIFIED ON S2000: inherited from the C1000 Gen 2 (c1000g2.py). The
// S2000 capture never toggled AC, so this command's effect is an inference.
constexpr uint16_t CMD_AC_OUTPUT = 0x4101;

constexpr uint16_t TELEMETRY_CMDS[] = {0xc900, 0xc421};

inline bool isTelemetryCmd(uint16_t cmd) {
  for (uint16_t c : TELEMETRY_CMDS)
    if (c == cmd) return true;
  return false;
}

// a1 01 21 a2 02 04 01 fe 04 <now LE32>
Bytes subscribePayload(uint32_t nowUnix);
// a1 01 21 a2 02 01 <01|00> fe 04 <now LE32>  (UNVERIFIED on S2000)
Bytes acOutputPayload(bool on, uint32_t nowUnix);

}  // namespace solix
