#pragma once
#include <cstdint>
#include <optional>
#include <string>

#include "solix/tlv.hpp"

namespace solix {

enum class ChargingStatus : uint8_t { Idle = 0, Discharging = 1, Charging = 2, Unknown = 255 };

// Field offsets from SolixBLE devices/as220.py (confirmed live on an S2000
// unless noted). Every field is optional because the S2000 omits TLVs.
struct Telemetry {
  std::optional<uint8_t> soc;                   // a5[3]
  std::optional<uint8_t> health;                // a5[4]
  std::optional<int8_t> temperatureC;           // a5[1] signed
  ChargingStatus charging = ChargingStatus::Unknown;  // a5[2]
  std::optional<uint16_t> powerOutW;            // a6[1:3]
  std::optional<uint16_t> acInW;                // a6[3:5]
  std::optional<uint16_t> timeRemainingTenths;  // a6[7:9], tenths of an hour
  std::optional<bool> acOutputOn;               // a7[1] == 1 (layout inherited from C1000G2)
  std::optional<uint16_t> acOutW;               // a7[2:4]
  std::optional<uint16_t> solarInW;             // a8[2:]
  std::optional<bool> usbOutputOn;              // aa[1] == 1 (aggregate)
  std::optional<uint16_t> usbW;                 // aa[2:]
  std::optional<bool> acInputConnected;         // f0[1] == 1
  std::optional<uint8_t> socMax;                // d9[4]
  std::optional<uint8_t> socMin;                // d9[5]
  std::string serial;                           // a2[3:20]
  std::string model;                            // a2[22:27]

  std::optional<uint16_t> inputW() const;   // acInW + solarInW
  std::optional<uint16_t> outputW() const;  // powerOutW, else acOutW + usbW
};

Telemetry decodeTelemetry(const TlvMap& m);

}  // namespace solix
