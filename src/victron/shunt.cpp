#include "victron/shunt.hpp"

#include <cstdio>
#include <cstdlib>

namespace victron {

namespace {
// Reads fields packed one after another, least significant bit first.
struct Bits {
  const uint8_t* p;
  size_t at = 0;
  uint32_t take(int width) {
    uint32_t v = 0;
    for (int i = 0; i < width; ++i, ++at) v |= static_cast<uint32_t>((p[at >> 3] >> (at & 7)) & 1u) << i;
    return v;
  }
};

int toSigned(uint32_t v, int width) {
  return (v & (1u << (width - 1))) ? static_cast<int>(v) - (1 << width) : static_cast<int>(v);
}
}  // namespace

bool parseAdvert(const uint8_t* mfg, size_t n, Advert& out) {
  // Company 0x02E1 (Victron Energy), then 0x10 for a product advertisement.
  if (n < 11 || mfg[0] != 0xE1 || mfg[1] != 0x02 || mfg[2] != 0x10) return false;
  out.model = static_cast<uint16_t>(mfg[4] | (mfg[5] << 8));
  out.recordType = mfg[6];
  out.counter = static_cast<uint16_t>(mfg[7] | (mfg[8] << 8));
  out.keyCheck = mfg[9];
  out.cipher = mfg + 10;
  out.cipherLen = n - 10;
  return true;
}

bool decodeBatteryMonitor(const uint8_t* plain, size_t n, Reading& out) {
  if (n < 15) return false;
  Bits b{plain};
  const uint32_t minutes = b.take(16);
  const uint32_t volts = b.take(16);
  out.alarm = static_cast<uint16_t>(b.take(16));
  const uint32_t aux = b.take(16);
  out.auxKind = static_cast<AuxKind>(b.take(2));
  out.aux.reset();
  if (out.auxKind == AuxKind::StarterVolts) {
    if (aux != 0x7FFF) out.aux = toSigned(aux, 16);
  } else if (out.auxKind != AuxKind::None && aux != 0xFFFF) {
    out.aux = static_cast<int>(aux);
  }
  const uint32_t amps = b.take(22);
  const uint32_t consumed = b.take(20);
  const uint32_t soc = b.take(10);
  out.minutesLeft = minutes == 0xFFFF ? std::nullopt : std::optional<uint16_t>(static_cast<uint16_t>(minutes));
  out.centivolts = volts == 0x7FFF ? std::nullopt : std::optional<int>(toSigned(volts, 16));
  out.milliamps = amps == 0x3FFFFF ? std::nullopt : std::optional<int>(toSigned(amps, 22));
  out.consumedDeciAh = consumed == 0xFFFFF ? std::nullopt : std::optional<int>(static_cast<int>(consumed));
  out.socTenths = soc == 0x3FF ? std::nullopt : std::optional<int>(static_cast<int>(soc));
  return true;
}

const char* auxName(const Reading& r) {
  switch (r.auxKind) {
    case AuxKind::StarterVolts: return "Starter battery";
    case AuxKind::MidpointVolts: return "Midpoint";
    case AuxKind::Temperature: return "Temperature";
    default: return "Aux input";
  }
}

std::string formatAux(const Reading& r) {
  if (!r.aux) return "--";
  char buf[20];
  if (r.auxKind == AuxKind::Temperature) {
    const int tenths = (*r.aux - 27315 + (*r.aux >= 27315 ? 5 : -5)) / 10;  // 0.1 degrees Celsius
    snprintf(buf, sizeof(buf), "%s%d.%d\xc2\xb0""C", tenths < 0 ? "-" : "", abs(tenths) / 10, abs(tenths) % 10);
  } else {
    const int v = *r.aux;
    snprintf(buf, sizeof(buf), "%s%d.%02d V", v < 0 ? "-" : "", abs(v) / 100, abs(v) % 100);
  }
  return buf;
}

const char* alarmText(uint16_t alarm) {
  static const char* const TEXT[] = {"Low voltage", "High voltage", "Low charge",  "Starter low",
                                     "Starter high", "Too cold",    "Too hot",     "Midpoint"};
  if (alarm == 0) return "None";
  for (int i = 0; i < 8; ++i)
    if (alarm & (1u << i)) return TEXT[i];
  return "Alarm";
}

std::optional<int> powerWatts(const Reading& r) {
  if (!r.centivolts || !r.milliamps) return std::nullopt;
  const long long microwatts = static_cast<long long>(*r.centivolts) * *r.milliamps * 10;
  return static_cast<int>((microwatts + (microwatts >= 0 ? 500000 : -500000)) / 1000000);
}

std::string formatSoc(const Reading& r) {
  if (!r.socTenths) return "--";
  char buf[16];
  snprintf(buf, sizeof(buf), "%d.%d%%", *r.socTenths / 10, *r.socTenths % 10);
  return buf;
}

std::string formatVolts(const Reading& r) {
  if (!r.centivolts) return "--";
  const int v = *r.centivolts;
  char buf[16];
  snprintf(buf, sizeof(buf), "%s%d.%02d V", v < 0 ? "-" : "", abs(v) / 100, abs(v) % 100);
  return buf;
}

std::string formatAmps(const Reading& r) {
  if (!r.milliamps) return "--";
  const int ma = *r.milliamps;
  const int mag = abs(ma);
  char buf[20];
  if (mag < 10000) {
    const int c = (mag + 5) / 10;  // hundredths
    snprintf(buf, sizeof(buf), "%s%d.%02d A", (ma < 0 && c) ? "-" : "", c / 100, c % 100);
  } else {
    const int d = (mag + 50) / 100;  // tenths
    snprintf(buf, sizeof(buf), "%s%d.%d A", ma < 0 ? "-" : "", d / 10, d % 10);
  }
  return buf;
}

std::string formatPower(const Reading& r) {
  const auto w = powerWatts(r);
  if (!w) return "--";
  char buf[16];
  snprintf(buf, sizeof(buf), "%d W", *w);
  return buf;
}

std::string formatConsumed(const Reading& r) {
  if (!r.consumedDeciAh) return "--";
  char buf[20];
  snprintf(buf, sizeof(buf), "%d.%d Ah", *r.consumedDeciAh / 10, *r.consumedDeciAh % 10);
  return buf;
}

std::string formatRemaining(const Reading& r) {
  if (!r.minutesLeft) return "--";
  const unsigned m = *r.minutesLeft;
  char buf[20];
  if (m >= 48 * 60) snprintf(buf, sizeof(buf), "%ud %uh", m / 1440, (m % 1440) / 60);
  else snprintf(buf, sizeof(buf), "%uh %um", m / 60, m % 60);
  return buf;
}

}  // namespace victron
