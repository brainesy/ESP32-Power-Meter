#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

#include "solix/bytes.hpp"

namespace solix {

// Static negotiation key/nonce and AAD shared by Anker Prime-family devices
// (SolixBLE prime_device.py).
constexpr uint8_t NEGOTIATION_KEY[16] = {0xb8, 0xff, 0x74, 0x22, 0x95, 0x5d, 0x4e, 0xb6,
                                         0xd5, 0x54, 0xa2, 0xc4, 0x70, 0x28, 0x05, 0x59};
constexpr uint8_t NEGOTIATION_NONCE[12] = {0x6b, 0xa3, 0xe3, 0xf2, 0xf3, 0xa6,
                                           0x0f, 0x29, 0x71, 0xce, 0x5d, 0x1f};
constexpr uint8_t AAD[16] = {0x33, 0x22, 0x11, 0x00, 0x77, 0x66, 0x55, 0x44,
                             0xbb, 0xaa, 0x99, 0x88, 0xff, 0xee, 0xdd, 0xcc};
constexpr size_t GCM_TAG_LEN = 16;

using PubKey = std::array<uint8_t, 64>;   // P-256 X||Y
using Secret = std::array<uint8_t, 32>;   // ECDH x-coordinate

struct ICrypto {
  virtual ~ICrypto() = default;
  // AES-128-GCM with the protocol AAD. out = ciphertext || 16-byte tag.
  virtual bool gcmSeal(const uint8_t key[16], const uint8_t nonce[12], const Bytes& pt, Bytes& out) = 0;
  // Returns false on tag mismatch or short input.
  virtual bool gcmOpen(const uint8_t key[16], const uint8_t nonce[12], const Bytes& ctAndTag, Bytes& out) = 0;
  // Fresh P-256 keypair; private part retained for ecdhShared.
  virtual bool ecdhGenerate(PubKey& pubXY) = 0;
  virtual bool ecdhShared(const PubKey& peerXY, Secret& secret) = 0;
  virtual void randomBytes(uint8_t* p, size_t n) = 0;
};

}  // namespace solix
