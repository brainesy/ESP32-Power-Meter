#pragma once
#include <map>
#include <optional>

#include "solix/bytes.hpp"

namespace solix {

// Reassembles fragmented telemetry payloads. First payload byte: high nibble =
// 1-based fragment index, low nibble = total fragments. total <= 1 passes the
// rest of the payload straight through.
class Reassembler {
 public:
  std::optional<Bytes> push(uint16_t cmd, const Bytes& payload);
  void reset();

 private:
  struct Pending {
    uint8_t total = 0;
    std::map<uint8_t, Bytes> parts;
  };
  std::map<uint16_t, Pending> pending_;
};

}  // namespace solix
