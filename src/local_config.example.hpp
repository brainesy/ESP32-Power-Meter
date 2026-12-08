#pragma once
// Copy this file to local_config.hpp (which git ignores) and fill it in.
// Without local_config.hpp the firmware builds with no Wi-Fi and no clock.
//
// Wi-Fi is only used for a few seconds at a time, to fetch the time of day
// (Waveshare board only). It must be a 2.4 GHz network; for an iPhone hotspot
// turn on "Maximise Compatibility". The apostrophe in a name like
// "Simon's iPhone" may be typed straight or curly.
#define WIFI_SSID "my network"
#define WIFI_PASSWORD "my password"
// POSIX time zone rule for the clock, e.g. Sydney/Melbourne:
#define CLOCK_TZ "AEST-10AEDT,M10.1.0,M4.1.0/3"
