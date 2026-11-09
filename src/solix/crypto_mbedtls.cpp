#ifndef HOST_TEST
#include "solix/crypto_mbedtls.hpp"

#include <cstring>

#include "esp_log.h"
#include "esp_random.h"
#include "mbedtls/gcm.h"

namespace solix {

static const char* TAG = "crypto";

namespace {
int espRng(void*, unsigned char* out, size_t len) {
  esp_fill_random(out, len);
  return 0;
}
}  // namespace

MbedtlsCrypto::MbedtlsCrypto() {
  mbedtls_ecp_group_init(&grp_);
  mbedtls_mpi_init(&d_);
  mbedtls_ecp_group_load(&grp_, MBEDTLS_ECP_DP_SECP256R1);
}

MbedtlsCrypto::~MbedtlsCrypto() {
  mbedtls_mpi_free(&d_);
  mbedtls_ecp_group_free(&grp_);
}

bool MbedtlsCrypto::gcmSeal(const uint8_t key[16], const uint8_t nonce[12], const Bytes& pt, Bytes& out) {
  mbedtls_gcm_context g;
  mbedtls_gcm_init(&g);
  out.resize(pt.size() + GCM_TAG_LEN);
  int rc = mbedtls_gcm_setkey(&g, MBEDTLS_CIPHER_ID_AES, key, 128);
  if (rc == 0) {
    rc = mbedtls_gcm_crypt_and_tag(&g, MBEDTLS_GCM_ENCRYPT, pt.size(), nonce, 12, AAD, sizeof(AAD), pt.data(),
                                   out.data(), GCM_TAG_LEN, out.data() + pt.size());
  }
  mbedtls_gcm_free(&g);
  return rc == 0;
}

bool MbedtlsCrypto::gcmOpen(const uint8_t key[16], const uint8_t nonce[12], const Bytes& ct, Bytes& out) {
  if (ct.size() < GCM_TAG_LEN) return false;
  const size_t n = ct.size() - GCM_TAG_LEN;
  mbedtls_gcm_context g;
  mbedtls_gcm_init(&g);
  out.resize(n);
  int rc = mbedtls_gcm_setkey(&g, MBEDTLS_CIPHER_ID_AES, key, 128);
  if (rc == 0) {
    rc = mbedtls_gcm_auth_decrypt(&g, n, nonce, 12, AAD, sizeof(AAD), ct.data() + n, GCM_TAG_LEN, ct.data(),
                                  out.data());
  }
  mbedtls_gcm_free(&g);
  if (rc != 0) out.clear();
  return rc == 0;
}

bool MbedtlsCrypto::publicFromPrivate(PubKey& pubXY) {
  mbedtls_ecp_point Q;
  mbedtls_ecp_point_init(&Q);
  int rc = mbedtls_ecp_mul(&grp_, &Q, &d_, &grp_.G, espRng, nullptr);
  if (rc == 0) {
    rc = mbedtls_mpi_write_binary(&Q.MBEDTLS_PRIVATE(X), pubXY.data(), 32);
    if (rc == 0) rc = mbedtls_mpi_write_binary(&Q.MBEDTLS_PRIVATE(Y), pubXY.data() + 32, 32);
  }
  mbedtls_ecp_point_free(&Q);
  havePrivate_ = (rc == 0);
  return rc == 0;
}

bool MbedtlsCrypto::ecdhGenerate(PubKey& pubXY) {
  int rc = mbedtls_ecp_gen_privkey(&grp_, &d_, espRng, nullptr);
  if (rc != 0) return false;
  return publicFromPrivate(pubXY);
}

bool MbedtlsCrypto::setPrivateForTest(const uint8_t d[32], PubKey& pubXY) {
  if (mbedtls_mpi_read_binary(&d_, d, 32) != 0) return false;
  return publicFromPrivate(pubXY);
}

bool MbedtlsCrypto::ecdhShared(const PubKey& peerXY, Secret& secret) {
  if (!havePrivate_) return false;
  mbedtls_ecp_point P;
  mbedtls_mpi z;
  mbedtls_ecp_point_init(&P);
  mbedtls_mpi_init(&z);
  int rc = mbedtls_mpi_read_binary(&P.MBEDTLS_PRIVATE(X), peerXY.data(), 32);
  if (rc == 0) rc = mbedtls_mpi_read_binary(&P.MBEDTLS_PRIVATE(Y), peerXY.data() + 32, 32);
  if (rc == 0) rc = mbedtls_mpi_lset(&P.MBEDTLS_PRIVATE(Z), 1);
  if (rc == 0) rc = mbedtls_ecp_check_pubkey(&grp_, &P);
  if (rc == 0) rc = mbedtls_ecdh_compute_shared(&grp_, &z, &P, &d_, espRng, nullptr);
  if (rc == 0) rc = mbedtls_mpi_write_binary(&z, secret.data(), 32);
  mbedtls_mpi_free(&z);
  mbedtls_ecp_point_free(&P);
  return rc == 0;
}

void MbedtlsCrypto::randomBytes(uint8_t* p, size_t n) { esp_fill_random(p, n); }

// --- self test against reference vectors ---------------------------------
namespace {
constexpr const char* V1_PT =
    "00a10103a2054553503332a307302e302e302e33a4114150434450544330473237343030343639a506007f1d6d77a0";
constexpr const char* V1_CT =
    "ab273ed1443f6ce1ae873a6a4c5f48e5ad49ade39ef581d2b5abb0027761bc0ce7aefc774aa08a9abf6c6914c6aa6b9eed987037bcc45ca0ca746ccd4b3b4d";
constexpr const char* V3_PT = "a104b61f8e6a";
constexpr const char* V3_CT = "0a8289cd685082a8e602296e778a389824d851a352c4";
constexpr const char* V4_PRIV = "754744d72984c378bc4fa77d7fcdf6bbb6d9df119fa9be4948eb8a3b4cd6071f";
constexpr const char* V4_PUB =
    "d5e3020a220079c96517fd47d6023df4f5530914cc6843aaad76cf888537c4cd7db4c879056ea7d5ff83696f0f32bd7034b251396bf0b1bb1f37a7446857d1a6";
constexpr const char* V4_DEV_PUB =
    "0217e617f0b6443928278f96999e69a23a4f2c152bdf6d6cdf66e5b80282d4ed194a7debcb97712d2dda3ca85aa8765a56f45fc758599652f2897c65306e5794";
constexpr const char* V4_SHARED = "0f67264f714c422c5599af57fcff3928697e1a4d0b5bc7af450e4b0c92639c79";
}  // namespace

bool cryptoSelftest(MbedtlsCrypto& c) {
  bool ok = true;
  Bytes out;
  if (!c.gcmSeal(NEGOTIATION_KEY, NEGOTIATION_NONCE, fromHex(V1_PT), out) || toHex(out) != V1_CT) {
    ESP_LOGE(TAG, "selftest V1 seal FAIL: %s", toHex(out).c_str());
    ok = false;
  }
  if (!c.gcmOpen(NEGOTIATION_KEY, NEGOTIATION_NONCE, fromHex(V1_CT), out) || toHex(out) != V1_PT) {
    ESP_LOGE(TAG, "selftest V1 open FAIL");
    ok = false;
  }
  if (!c.gcmSeal(NEGOTIATION_KEY, NEGOTIATION_NONCE, fromHex(V3_PT), out) || toHex(out) != V3_CT) {
    ESP_LOGE(TAG, "selftest V3 seal FAIL: %s", toHex(out).c_str());
    ok = false;
  }
  Bytes tampered = fromHex(V1_CT);
  tampered.back() ^= 1;
  if (c.gcmOpen(NEGOTIATION_KEY, NEGOTIATION_NONCE, tampered, out)) {
    ESP_LOGE(TAG, "selftest tampered tag accepted FAIL");
    ok = false;
  }
  PubKey pub{};
  Secret secret{};
  Bytes priv = fromHex(V4_PRIV);
  if (!c.setPrivateForTest(priv.data(), pub) || toHex(pub.data(), 64) != V4_PUB) {
    ESP_LOGE(TAG, "selftest V4 pubkey FAIL: %s", toHex(pub.data(), 64).c_str());
    ok = false;
  }
  Bytes devPub = fromHex(V4_DEV_PUB);
  PubKey peer{};
  memcpy(peer.data(), devPub.data(), 64);
  if (!c.ecdhShared(peer, secret) || toHex(secret.data(), 32) != V4_SHARED) {
    ESP_LOGE(TAG, "selftest V4 shared FAIL: %s", toHex(secret.data(), 32).c_str());
    ok = false;
  }
  // Leave the object with a fresh random key so the test scalar is never used live.
  c.ecdhGenerate(pub);
  if (ok) ESP_LOGI(TAG, "crypto selftest: PASS");
  return ok;
}

}  // namespace solix
#endif
