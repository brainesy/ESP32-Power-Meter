#pragma once
#ifndef HOST_TEST
#include <cstdint>

namespace ble {

// Time of day from a phone. The gauge advertises as a Bluetooth accessory;
// once it has been paired with an iPhone (Settings > Bluetooth), the phone
// reconnects by itself whenever it is near, the gauge reads the time from the
// phone's Current Time Service and hangs up. It does so at start-up and then
// hourly, advertising for a minute each time; if the phone is not in range it
// gives up until the next hour. A gauge that has not been paired advertises
// for five minutes after start-up: restart it to pair. Only on the Waveshare board; elsewhere
// both calls do nothing.

// Pairing settings and the gauge's own name. Call before the host task starts.
void phoneTimeConfigure();
// Starts advertising. Call each time the host has synced with the controller.
void phoneTimeOnSync(uint8_t ownAddrType);

}  // namespace ble
#endif
