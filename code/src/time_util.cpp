#include "time_util.h"

namespace {
// Days since 1970-01-01 for a proleptic Gregorian date (Howard Hinnant).
int64_t daysFromCivil(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return (int64_t)era * 146097 + (int64_t)doe - 719468;
}

const char* const DAYS[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
const char* const MONTHS[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                              "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
}  // namespace

time_t parseIsoUtc(const char* s) {
  int Y, M, D, h = 0, m = 0, sec = 0;
  if (!s || sscanf(s, "%d-%d-%dT%d:%d:%d", &Y, &M, &D, &h, &m, &sec) < 3) return 0;
  return (time_t)(daysFromCivil(Y, M, D) * 86400 + h * 3600 + m * 60 + sec);
}

bool timeIsSet() { return time(nullptr) > 1700000000; }

String formatKickoff(time_t t, bool timeKnown) {
  struct tm k, now;
  localtime_r(&t, &k);
  time_t n = time(nullptr);
  localtime_r(&n, &now);

  char day[24];
  time_t tomorrow = n + 86400;
  struct tm tm2;
  localtime_r(&tomorrow, &tm2);
  if (timeIsSet() && k.tm_year == now.tm_year && k.tm_yday == now.tm_yday) {
    strcpy(day, "Today");
  } else if (timeIsSet() && k.tm_year == tm2.tm_year && k.tm_yday == tm2.tm_yday) {
    strcpy(day, "Tomorrow");
  } else {
    snprintf(day, sizeof(day), "%s %s %d", DAYS[k.tm_wday], MONTHS[k.tm_mon], k.tm_mday);
  }

  char buf[48];
  if (!timeKnown) {
    snprintf(buf, sizeof(buf), "%s, time TBD", day);
  } else {
    int h12 = k.tm_hour % 12 == 0 ? 12 : k.tm_hour % 12;
    snprintf(buf, sizeof(buf), "%s, %d:%02d %s", day, h12, k.tm_min,
             k.tm_hour < 12 ? "AM" : "PM");
  }
  return buf;
}

String formatCountdownShort(long secs) {
  if (secs < 0) secs = 0;
  char buf[16];
  long d = secs / 86400, h = secs % 86400 / 3600, m = secs % 3600 / 60, s = secs % 60;
  if (d > 0) snprintf(buf, sizeof(buf), "%ldd %02ldh", d, h);
  else if (h > 0) snprintf(buf, sizeof(buf), "%ldh %02ldm", h, m);
  else snprintf(buf, sizeof(buf), "%02ld:%02ld", m, s);
  return buf;
}
