#if !defined(HOST_TEST) && defined(BOARD_WAVESHARE_43)
// Waveshare ESP32-S3-Touch-LCD-4.3: the RGB panel needs the chip running, so
// there is no light sleep. Sleeping turns the backlight off; the tick's touch
// polling wakes it.
#include "board/power.hpp"

#include "driver/usb_serial_jtag.h"

namespace board {

void powerInit(WakeFn) {}
void allowLightSleep(bool) {}
bool consumeMissedWake() { return false; }
bool usbHostConnected() { return usb_serial_jtag_is_connected(); }
int consumeWakeSource() { return 0; }
uint32_t chipSleptUs() { return 0; }

}  // namespace board
#endif
