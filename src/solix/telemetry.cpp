#include "solix/telemetry.hpp"

namespace solix {

namespace {
template <typename T>
std::optional<T> u(const TlvMap& m, uint8_t id, size_t b, size_t e) {
  auto v = tlvUintLE(m, id, b, e);
  if (!v) return std::nullopt;
  return static_cast<T>(*v);
}

std::optional<bool> flag(const TlvMap& m, uint8_t id, size_t at) {
  auto v = tlvUintLE(m, id, at, at + 1);
  if (!v) return std::nullopt;
  return *v == 1;
}

std::optional<uint16_t> sum(std::optional<uint16_t> a, std::optional<uint16_t> b) {
  if (!a && !b) return std::nullopt;
  return static_cast<uint16_t>(a.value_or(0) + b.value_or(0));
}
}  // namespace

std::optional<uint16_t> Telemetry::inputW() const { return sum(acInW, solarInW); }

std::optional<uint16_t> Telemetry::outputW() const {
  if (powerOutW) return powerOutW;
  return sum(acOutW, usbW);
}

Telemetry decodeTelemetry(const TlvMap& m) {
  Telemetry t;
  t.temperatureC = [&]() -> std::optional<int8_t> {
    auto v = tlvIntLE(m, 0xa5, 1, 2);
    if (!v) return std::nullopt;
    return static_cast<int8_t>(*v);
  }();
  if (auto c = tlvUintLE(m, 0xa5, 2, 3); c && *c <= 2) t.charging = static_cast<ChargingStatus>(*c);
  t.soc = u<uint8_t>(m, 0xa5, 3, 4);
  t.health = u<uint8_t>(m, 0xa5, 4, 5);
  t.powerOutW = u<uint16_t>(m, 0xa6, 1, 3);
  t.acInW = u<uint16_t>(m, 0xa6, 3, 5);
  t.timeRemainingTenths = u<uint16_t>(m, 0xa6, 7, 9);
  t.acOutputOn = flag(m, 0xa7, 1);
  t.acOutW = u<uint16_t>(m, 0xa7, 2, 4);
  t.solarInW = u<uint16_t>(m, 0xa8, 2, 0);
  t.usbOutputOn = flag(m, 0xaa, 1);
  t.usbW = u<uint16_t>(m, 0xaa, 2, 0);
  t.acInputConnected = flag(m, 0xf0, 1);
  t.socMax = u<uint8_t>(m, 0xd9, 4, 5);
  t.socMin = u<uint8_t>(m, 0xd9, 5, 6);
  t.serial = tlvAscii(m, 0xa2, 3, 20).value_or("");
  t.model = tlvAscii(m, 0xa2, 22, 27).value_or("");
  return t;
}

}  // namespace solix
