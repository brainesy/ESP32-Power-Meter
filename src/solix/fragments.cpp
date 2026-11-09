#include "solix/fragments.hpp"

namespace solix {

void Reassembler::reset() { pending_.clear(); }

std::optional<Bytes> Reassembler::push(uint16_t cmd, const Bytes& payload) {
  if (payload.empty()) return std::nullopt;
  const uint8_t index = (payload[0] >> 4) & 0x0f;
  const uint8_t total = payload[0] & 0x0f;
  Bytes body(payload.begin() + 1, payload.end());
  if (total <= 1) return body;

  Pending& p = pending_[cmd];
  const bool newSequence = (index == 1 && p.parts.count(1)) || p.total != total;
  if (newSequence) {
    p.parts.clear();
    p.total = total;
  }
  p.parts[index] = std::move(body);
  if (p.parts.size() < total) return std::nullopt;

  Bytes out;
  for (auto& [i, part] : p.parts) append(out, part);
  pending_.erase(cmd);
  return out;
}

}  // namespace solix
