#pragma once
#ifndef HOST_TEST

namespace net {

// Fetches the time of day over Wi-Fi in the background: at start-up, again
// until it succeeds, then a few times a day. Wi-Fi is switched off between
// attempts. Does nothing on a build with no Wi-Fi details (local_config.hpp).
void clockSyncStart();

// Sets the clock from a local date and time (as a phone reports it).
void clockSetLocal(int year, int month, int day, int hour, int minute, int second);

// True once the time of day is known. time() and localtime_r() are then right.
bool clockValid();

}  // namespace net
#endif
