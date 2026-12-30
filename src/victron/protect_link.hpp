#pragma once
#ifndef HOST_TEST
#include <cstdint>
#include <functional>

namespace victron {

// The Bluetooth link to a Victron Smart BatteryProtect, which switches the
// battery's loads. The gauge connects only to ask the state or to change it,
// then hangs up, so that VictronConnect can still reach the device. It pairs
// with the device's PIN, which is built in from secrets.hpp along with the
// device's address. Only on the larger boards.

struct ProtectStatus {
  bool configured = false;  // an address and PIN are built in
  bool known = false;       // the state has been read since the gauge started
  bool on = false;          // the switch setting: on, or off
  bool outputOn = false;    // what the output is actually doing (it stays off on a flat battery)
  bool busy = false;        // a connection is in progress
  bool failed = false;      // the last attempt failed
  uint32_t finishedMs = 0;  // when the last attempt ended (lv_tick_get clock; 0 if none)
};

// holdScan(true) asks the S2000 link to stop scanning while this one connects.
void protectInit(std::function<void(bool)> holdScan);
ProtectStatus protectStatus();
// Each starts a connection in the background; ignored while one is running.
void protectQuery();
void protectSet(bool on);

}  // namespace victron
#endif
