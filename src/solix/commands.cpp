#include "solix/commands.hpp"

namespace solix {

namespace {
Bytes withTimestamp(Bytes payload, uint32_t nowUnix) {
  payload.push_back(0xfe);
  payload.push_back(0x04);
  appendU32LE(payload, nowUnix);
  return payload;
}
}  // namespace

Bytes subscribePayload(uint32_t nowUnix) { return withTimestamp(fromHex("a10121a2020401"), nowUnix); }

Bytes acOutputPayload(bool on, uint32_t nowUnix) {
  Bytes p = fromHex("a10121a20201");
  p.push_back(on ? 0x01 : 0x00);
  return withTimestamp(std::move(p), nowUnix);
}

}  // namespace solix
