#pragma once
#ifndef HOST_TEST
#include <cstdint>

namespace ble {

// Time of day from a phone. The gauge advertises as a Bluetooth accessory;
// once it has been paired with an iPhone (Settings > Bluetooth), the phone
// reconnects by itself whenever it is near. The gauge reads the time from the
// phone's Current Time Service on connecting and then hourly, and keeps the
// link up in between at a pace that lets the chip sleep.
//
// It advertises for a minute at start-up and whenever the link is lost. If
// the phone does not answer it goes quiet and tries again in an hour, or in
// five minutes while it has no time at all. A gauge that has not been paired
// advertises for five minutes after start-up: restart it to pair. Only on the
// Waveshare board; elsewhere both calls do nothing.

// Pairing settings and the gauge's own name. Call before the host task starts.
void phoneTimeConfigure();
// Starts advertising. Call each time the host has synced with the controller.
void phoneTimeOnSync(uint8_t ownAddrType);
// Is the phone connected right now?
bool phoneConnected();

}  // namespace ble
#endif
