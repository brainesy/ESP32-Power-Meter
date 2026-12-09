#ifndef HOST_TEST
#include "clock.hpp"

#include <atomic>
#include <ctime>
#include <sys/time.h>

namespace wallclock {
namespace {
std::atomic<bool> g_valid{false};
}

bool valid() { return g_valid.load(); }

// No time zone is configured: the chip keeps the phone's local time as if it
// were UTC, so what is shown is what the phone said. Daylight saving and
// travel are picked up at the next read from the phone.
void setLocal(int year, int month, int day, int hour, int minute, int second) {
  struct tm tm = {};
  tm.tm_year = year - 1900;
  tm.tm_mon = month - 1;
  tm.tm_mday = day;
  tm.tm_hour = hour;
  tm.tm_min = minute;
  tm.tm_sec = second;
  tm.tm_isdst = -1;
  const time_t t = mktime(&tm);
  if (t == static_cast<time_t>(-1)) return;
  const struct timeval tv = {t, 0};
  settimeofday(&tv, nullptr);
  g_valid.store(true);
}

}  // namespace wallclock
#endif
