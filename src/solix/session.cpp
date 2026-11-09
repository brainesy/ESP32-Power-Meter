#include "solix/session.hpp"

#include "solix/tlv.hpp"

namespace solix {

Session::Session(ICrypto& crypto, SessionConfig cfg, uint32_t sessionUnixTime)
    : crypto_(crypto), cfg_(std::move(cfg)), ts_(sessionUnixTime) {}

Bytes Session::tsTlv() const {
  Bytes b = {0xa1, 0x04};
  appendU32LE(b, ts_);
  return b;
}

Bytes Session::uuidTlv() const {
  Bytes b = {0xa2, static_cast<uint8_t>(cfg_.clientUuid.size())};
  append(b, cfg_.clientUuid);
  return b;
}

Bytes Session::negoPacket(uint16_t cmd, const Bytes& plaintext) const {
  Bytes ct;
  crypto_.gcmSeal(NEGOTIATION_KEY, NEGOTIATION_NONCE, plaintext, ct);
  return buildPacket(PATTERN_NEGOTIATION, cmd, ct);
}

bool Session::openNego(const Bytes& ctTag, Bytes& out) const {
  return crypto_.gcmOpen(NEGOTIATION_KEY, NEGOTIATION_NONCE, ctTag, out);
}

Bytes Session::sealSession(const Bytes& plaintext) const {
  Bytes ct;
  crypto_.gcmSeal(secret_.data(), secret_.data() + 16, plaintext, ct);
  return ct;
}

bool Session::openSession(const Bytes& ctTag, Bytes& out) const {
  if (!haveSecret_) return false;
  return crypto_.gcmOpen(secret_.data(), secret_.data() + 16, ctTag, out);
}

Bytes Session::buildSessionPacket(uint16_t cmd, const Bytes& plaintext) const {
  return buildPacket(PATTERN_SESSION_TX, cmd, sealSession(plaintext));
}

Bytes Session::start() {
  authed_ = false;
  haveSecret_ = false;
  return negoPacket(0x4001, tsTlv());
}

std::vector<Bytes> Session::onNegotiationPacket(uint16_t cmd, const Bytes& payload) {
  std::vector<Bytes> out;
  if (authed_ && (cmd == 0x4822 || cmd == 0x4827)) return out;

  switch (cmd) {
    case 0x4801: {
      Bytes pt = tsTlv();
      append(pt, fromHex("a30120a40200f0"));
      out.push_back(negoPacket(0x4003, pt));
      break;
    }
    case 0x4803:
      out.push_back(negoPacket(0x4029, tsTlv()));
      break;
    case 0x4829: {
      Bytes dec;
      if (openNego(payload, dec) && !dec.empty()) {
        TlvMap m = parseTlv(dec.data() + 1, dec.size() - 1);
        if (auto s = tlvAscii(m, 0xa4, 0, 0)) serial_ = *s;
      }
      Bytes pt = tsTlv();
      append(pt, fromHex("a30120a402fd00a50144a60102"));
      out.push_back(negoPacket(0x4005, pt));
      break;
    }
    case 0x4805: {
      PubKey pub{};
      if (!crypto_.ecdhGenerate(pub)) break;
      Bytes pt = {0xa1, 0x40};
      pt.insert(pt.end(), pub.begin(), pub.end());
      out.push_back(negoPacket(0x4021, pt));
      break;
    }
    case 0x4821: {
      Bytes dec;
      if (!openNego(payload, dec) || dec.empty()) break;
      TlvMap m = parseTlv(dec.data() + 1, dec.size() - 1);
      auto it = m.find(0xa1);
      if (it == m.end() || it->second.size() != 64) break;
      PubKey peer{};
      std::copy(it->second.begin(), it->second.end(), peer.begin());
      if (!crypto_.ecdhShared(peer, secret_)) break;
      haveSecret_ = true;
      Bytes pt = tsTlv();
      if (cfg_.bindMode) append(pt, uuidTlv());
      append(pt, fromHex("a30440380000"));
      pt.push_back(0xa5);
      pt.push_back(static_cast<uint8_t>(cfg_.timezone.size()));
      append(pt, cfg_.timezone);
      out.push_back(buildPacket(PATTERN_NEGOTIATION, 0x4022, sealSession(pt)));
      break;
    }
    case 0x4822: {
      if (!haveSecret_) break;
      Bytes pt = tsTlv();
      append(pt, uuidTlv());
      out.push_back(buildPacket(PATTERN_NEGOTIATION, 0x4027, sealSession(pt)));
      break;
    }
    case 0x4827: {
      if (!haveSecret_) break;
      Bytes pt;
      if (cfg_.bindMode && !serial_.empty()) {
        pt = tsTlv();
        append(pt, uuidTlv());
        pt.push_back(0xa3);
        pt.push_back(static_cast<uint8_t>(serial_.size()));
        append(pt, serial_);
        append(pt, fromHex("a40100"));
      } else {
        pt = fromHex("a10121a2020401fe04");
        appendU32LE(pt, ts_);
      }
      out.push_back(buildPacket(PATTERN_NEGOTIATION, 0x4023, sealSession(pt)));
      break;
    }
    case 0x4823: {
      if (!haveSecret_) break;
      authed_ = true;
      Bytes dec;
      if (openSession(payload, dec) && !dec.empty()) {
        TlvMap m = parseTlv(dec.data() + 1, dec.size() - 1);
        if (auto s = tlvAscii(m, 0xa1, 0, 0); s && s->size() >= 10) serial_ = *s;
      }
      break;
    }
    default:
      break;
  }
  return out;
}

}  // namespace solix
