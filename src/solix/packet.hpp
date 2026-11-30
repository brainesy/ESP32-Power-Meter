#pragma once
#include <array>
#include <optional>

#include "solix/bytes.hpp"

namespace solix {

using Pattern = std::array<uint8_t, 3>;

constexpr Pattern PATTERN_NEGOTIATION = {0x03, 0x00, 0x01};
constexpr Pattern PATTERN_SESSION_TX = {0x03, 0x00, 0x0f};
constexpr Pattern PATTERN_SESSION_RX_A = {0x03, 0x01, 0x0f};
constexpr Pattern PATTERN_SESSION_RX_B = {0x03, 0x01, 0x11};

struct Packet {
  Pattern pattern{};
  uint16_t cmd = 0;
  Bytes payload;
};

// Packet layout: ff 09 | len LE16 (whole packet) | pattern[3] | cmd BE16 | payload | xor checksum
constexpr size_t PACKET_OVERHEAD = 2 + 2 + 3 + 2 + 1;

uint8_t xorChecksum(const uint8_t* p, size_t n);
Bytes buildPacket(const Pattern& pattern, uint16_t cmd, const Bytes& payload);
std::optional<Packet> splitPacket(const Bytes& raw);

}  // namespace solix
