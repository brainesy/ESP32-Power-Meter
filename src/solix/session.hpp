#pragma once
#include <string>
#include <vector>

#include "solix/crypto.hpp"
#include "solix/packet.hpp"

namespace solix {

struct SessionConfig {
  std::string clientUuid;  // 36-char UUID string
  bool bindMode = false;
  std::string timezone = "GMT0";
};

// AS220 negotiation + bind handshake (SolixBLE devices/as220.py). Pure: takes
// incoming negotiation packets, returns packets to write.
class Session {
 public:
  Session(ICrypto& crypto, SessionConfig cfg, uint32_t sessionUnixTime);

  Bytes start();  // stage 0x4001
  std::vector<Bytes> onNegotiationPacket(uint16_t cmd, const Bytes& payload);

  bool authed() const { return authed_; }
  bool hasSharedSecret() const { return haveSecret_; }
  const std::string& deviceSerial() const { return serial_; }
  bool bindMode() const { return cfg_.bindMode; }

  Bytes sealSession(const Bytes& plaintext) const;
  bool openSession(const Bytes& ctTag, Bytes& out) const;
  Bytes buildSessionPacket(uint16_t cmd, const Bytes& plaintext) const;

 private:
  ICrypto& crypto_;
  SessionConfig cfg_;
  uint32_t ts_;
  Secret secret_{};
  bool haveSecret_ = false;
  bool authed_ = false;
  std::string serial_;

  Bytes tsTlv() const;  // a1 04 <ts LE>
  Bytes uuidTlv() const;  // a2 24 <uuid>
  Bytes negoPacket(uint16_t cmd, const Bytes& plaintext) const;
  bool openNego(const Bytes& ctTag, Bytes& out) const;
};

}  // namespace solix
