#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

// Victron SmartShunt "Instant readout": the shunt broadcasts its readings in
// its Bluetooth advertisements, encrypted with a key that the VictronConnect
// app shows. Nothing connects to the shunt. This file is the part that needs
// no hardware: picking the advertisement apart and decoding the readings.
namespace victron {

// One encrypted advertisement.
struct Advert {
  uint16_t model = 0;
  uint8_t recordType = 0;  // 0x02 is a battery monitor
  uint16_t counter = 0;    // start of the AES-CTR counter, changes every broadcast
  uint8_t keyCheck = 0;    // equals the first byte of the key
  const uint8_t* cipher = nullptr;
  size_t cipherLen = 0;
};
constexpr uint8_t RECORD_BATTERY_MONITOR = 0x02;

// mfg is an advertisement's manufacturer data, starting with the company
// number. False unless it is a Victron instant-readout broadcast.
bool parseAdvert(const uint8_t* mfg, size_t n, Advert& out);

// A battery monitor's readings. A value the shunt does not have is empty.
struct Reading {
  std::optional<uint16_t> minutesLeft;  // empty also means "not discharging"
  std::optional<int> centivolts;        // 0.01 V
  std::optional<int> milliamps;         // negative while discharging
  std::optional<int> consumedDeciAh;    // 0.1 Ah drawn since the battery was last full
  std::optional<int> socTenths;         // 0.1 %
  uint16_t alarm = 0;
};

// plain is the decrypted payload (15 bytes or more).
bool decodeBatteryMonitor(const uint8_t* plain, size_t n, Reading& out);

// Text for the screen. "--" when the value is missing.
std::string formatSoc(const Reading& r);        // "87.5%"
std::string formatVolts(const Reading& r);      // "13.24 V"
std::string formatAmps(const Reading& r);       // "-12.3 A", "0.45 A"
std::string formatPower(const Reading& r);      // "-163 W"
std::string formatConsumed(const Reading& r);   // "23.4 Ah"
std::string formatRemaining(const Reading& r);  // "4h 6m", "3d 2h"
// Watts, from volts times amps.
std::optional<int> powerWatts(const Reading& r);

}  // namespace victron
