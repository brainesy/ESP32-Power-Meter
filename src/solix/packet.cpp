#include "solix/packet.hpp"

namespace solix {

uint8_t xorChecksum(const uint8_t* p, size_t n) {
  uint8_t x = 0;
  for (size_t i = 0; i < n; ++i) x ^= p[i];
  return x;
}

Bytes buildPacket(const Pattern& pattern, uint16_t cmd, const Bytes& payload) {
  const size_t len = PACKET_OVERHEAD + payload.size();
  Bytes out;
  out.reserve(len);
  out.push_back(0xff);
  out.push_back(0x09);
  out.push_back(static_cast<uint8_t>(len & 0xff));
  out.push_back(static_cast<uint8_t>(len >> 8));
  out.insert(out.end(), pattern.begin(), pattern.end());
  out.push_back(static_cast<uint8_t>(cmd >> 8));
  out.push_back(static_cast<uint8_t>(cmd & 0xff));
  append(out, payload);
  out.push_back(xorChecksum(out.data(), out.size()));
  return out;
}

std::optional<Packet> splitPacket(const Bytes& raw) {
  if (raw.size() < PACKET_OVERHEAD) return std::nullopt;
  if (raw[0] != 0xff || raw[1] != 0x09) return std::nullopt;
  const size_t len = raw[2] | (static_cast<size_t>(raw[3]) << 8);
  if (len != raw.size()) return std::nullopt;
  if (xorChecksum(raw.data(), raw.size() - 1) != raw.back()) return std::nullopt;
  Packet p;
  p.pattern = {raw[4], raw[5], raw[6]};
  p.cmd = static_cast<uint16_t>((raw[7] << 8) | raw[8]);
  p.payload.assign(raw.begin() + 9, raw.end() - 1);
  return p;
}

}  // namespace solix
