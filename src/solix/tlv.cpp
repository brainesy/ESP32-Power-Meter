#include "solix/tlv.hpp"

namespace solix {

TlvMap parseTlv(const uint8_t* p, size_t n) {
  TlvMap out;
  size_t i = 0;
  if (n > 0 && p[0] == 0x00) i = 1;
  while (i < n) {
    const uint8_t id = p[i++];
    if (i >= n) {
      out[id] = Bytes{};
      break;
    }
    const size_t len = p[i++];
    if (i + len > n) break;  // truncated entry: keep what we have
    out[id] = Bytes(p + i, p + i + len);
    i += len;
  }
  return out;
}

namespace {
const Bytes* slice(const TlvMap& m, uint8_t id, size_t begin, size_t& end) {
  auto it = m.find(id);
  if (it == m.end()) return nullptr;
  const Bytes& d = it->second;
  if (end == 0) end = d.size();
  if (begin >= end || end > d.size()) return nullptr;
  return &d;
}
}  // namespace

std::optional<uint32_t> tlvUintLE(const TlvMap& m, uint8_t id, size_t begin, size_t end) {
  const Bytes* d = slice(m, id, begin, end);
  if (!d) return std::nullopt;
  uint32_t v = 0;
  const size_t width = end - begin;
  for (size_t k = 0; k < width && k < 4; ++k) v |= static_cast<uint32_t>((*d)[begin + k]) << (8 * k);
  return v;
}

std::optional<int32_t> tlvIntLE(const TlvMap& m, uint8_t id, size_t begin, size_t end) {
  const Bytes* d = slice(m, id, begin, end);
  if (!d) return std::nullopt;
  const size_t width = end - begin;
  uint32_t v = 0;
  for (size_t k = 0; k < width && k < 4; ++k) v |= static_cast<uint32_t>((*d)[begin + k]) << (8 * k);
  if (width < 4) {
    const uint32_t signBit = 1u << (8 * width - 1);
    if (v & signBit) v |= ~((signBit << 1) - 1);
  }
  return static_cast<int32_t>(v);
}

std::optional<std::string> tlvAscii(const TlvMap& m, uint8_t id, size_t begin, size_t end) {
  const Bytes* d = slice(m, id, begin, end);
  if (!d) return std::nullopt;
  return std::string(d->begin() + begin, d->begin() + end);
}

}  // namespace solix
