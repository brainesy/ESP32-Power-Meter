#pragma once
#ifndef HOST_TEST

// Time of day. The boards have no clock chip, so the time is unknown until
// something supplies it (the paired phone, see ble/phone_time.hpp) and is
// counted by the chip from then on.
namespace wallclock {

// Sets the clock from a local date and time, as a phone reports it.
void setLocal(int year, int month, int day, int hour, int minute, int second);

// True once the time of day is known. time() and localtime_r() are then right.
bool valid();

}  // namespace wallclock
#endif
