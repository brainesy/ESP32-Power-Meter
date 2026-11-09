#pragma once
#include <algorithm>

#include "solix/crypto.hpp"

namespace solix {

// Test double: "encryption" is identity plus a fixed 16-byte tag of 0xEE, so
// tests can read plaintexts straight out of packets.
class FakeCrypto : public ICrypto {
 public:
  static constexpr uint8_t TAG_BYTE = 0xee;
  bool gcmSeal(const uint8_t*, const uint8_t*, const Bytes& pt, Bytes& out) override {
    out = pt;
    out.insert(out.end(), GCM_TAG_LEN, TAG_BYTE);
    return true;
  }
  bool gcmOpen(const uint8_t*, const uint8_t*, const Bytes& ct, Bytes& out) override {
    if (ct.size() < GCM_TAG_LEN) return false;
    if (!std::all_of(ct.end() - GCM_TAG_LEN, ct.end(), [](uint8_t b) { return b == TAG_BYTE; })) return false;
    out.assign(ct.begin(), ct.end() - GCM_TAG_LEN);
    return true;
  }
  bool ecdhGenerate(PubKey& pub) override {
    pub.fill(0x11);
    return true;
  }
  bool ecdhShared(const PubKey&, Secret& secret) override {
    secret.fill(0x22);
    return true;
  }
  void randomBytes(uint8_t* p, size_t n) override {
    for (size_t i = 0; i < n; ++i) p[i] = static_cast<uint8_t>(counter_++);
  }

 private:
  uint8_t counter_ = 0;
};

}  // namespace solix
