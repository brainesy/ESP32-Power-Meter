#pragma once
#include <cstdint>

namespace store {

// The board has no clock. Protocol timestamps are build time + uptime, but the
// S2000 may reject a timestamp older than one it has already seen from this
// client, so a high-water mark is persisted and resumed after a reboot.
constexpr uint32_t EPOCH_RESUME_MARGIN_S = 60;

inline uint32_t chooseStartEpoch(uint32_t buildEpoch, uint32_t savedHighWater) {
  if (savedHighWater == 0) return buildEpoch;
  const uint32_t resumed = savedHighWater + EPOCH_RESUME_MARGIN_S;
  return resumed > buildEpoch ? resumed : buildEpoch;
}

}  // namespace store
