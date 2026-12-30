#pragma once
#ifndef HOST_TEST
#include <cstdint>
#include <functional>
#include <string>

#include "solix/bytes.hpp"

namespace ble {

struct CentralCallbacks {
  std::function<void(const uint8_t addr[6], uint8_t type, const std::string& name)> onFound;
  std::function<void()> onConnected;      // after MTU, discovery and CCCD subscription
  std::function<void()> onDisconnected;
  std::function<void(const solix::Bytes&)> onNotify;
};

// NimBLE central: scans for Anker SOLIX devices (16-bit service UUID 0xFF09),
// connects, discovers the command/telemetry characteristics and relays bytes.
class Central {
 public:
  void init(CentralCallbacks cb);
  void startScan();
  void stopScan();
  void connect(const uint8_t addr[6], uint8_t type);
  void disconnect();
  bool write(const solix::Bytes& packet);
  bool connected() const;
  // Low power (gauge asleep): slow connection interval and a sparse scan.
  // Safe to call repeatedly; re-applies the settings to the current link.
  void setLowPower(bool on);
  // Keep listening for broadcasts (the SmartShunt's readings) whenever the
  // gauge is awake, including while it is connected to the S2000.
  void setBackgroundScan(bool on);
  // Stops all scanning while another link (the BatteryProtect's) connects.
  void holdScan(bool hold);
};

}  // namespace ble
#endif
