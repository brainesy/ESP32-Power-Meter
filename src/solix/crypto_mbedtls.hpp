#pragma once
#ifndef HOST_TEST
#include "mbedtls/ecdh.h"
#include "mbedtls/ecp.h"

#include "solix/crypto.hpp"

namespace solix {

class MbedtlsCrypto : public ICrypto {
 public:
  MbedtlsCrypto();
  ~MbedtlsCrypto() override;
  bool gcmSeal(const uint8_t key[16], const uint8_t nonce[12], const Bytes& pt, Bytes& out) override;
  bool gcmOpen(const uint8_t key[16], const uint8_t nonce[12], const Bytes& ctAndTag, Bytes& out) override;
  bool ecdhGenerate(PubKey& pubXY) override;
  bool ecdhShared(const PubKey& peerXY, Secret& secret) override;
  void randomBytes(uint8_t* p, size_t n) override;

  // Test hook: use a fixed private scalar (big-endian 32 bytes) and compute the
  // public key from it. Returns the public key through pubXY.
  bool setPrivateForTest(const uint8_t d[32], PubKey& pubXY);

 private:
  mbedtls_ecp_group grp_;
  mbedtls_mpi d_;
  bool havePrivate_ = false;
  bool publicFromPrivate(PubKey& pubXY);
};

// Checks the mbedTLS implementation against the reference vectors (V1, V3, V4).
// Logs "crypto selftest: PASS" or the failing vector names. Returns true on PASS.
bool cryptoSelftest(MbedtlsCrypto& c);

}  // namespace solix
#endif
