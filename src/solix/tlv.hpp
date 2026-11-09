#pragma once
#include <map>
#include <optional>
#include <string>

#include "solix/bytes.hpp"

namespace solix {

// Parameter id -> raw data. Payload format: [00] (id 1B, len 1B, data lenB)*
using TlvMap = std::map<uint8_t, Bytes>;

// Never throws. A leading 0x00 status byte is skipped. A truncated final
// entry stops parsing; what was parsed so far is returned.
TlvMap parseTlv(const uint8_t* p, size_t n);

// Slice [begin, end) of the id's data, little-endian. end == 0 means "to the
// end". Absent id or invalid slice -> nullopt. Slices wider than 4 bytes use
// the low 4 bytes only.
std::optional<uint32_t> tlvUintLE(const TlvMap& m, uint8_t id, size_t begin, size_t end);
std::optional<int32_t> tlvIntLE(const TlvMap& m, uint8_t id, size_t begin, size_t end);
std::optional<std::string> tlvAscii(const TlvMap& m, uint8_t id, size_t begin, size_t end);

}  // namespace solix
