#pragma once
#include <Arduino.h>
#include <time.h>

// "2026-12-22T01:15Z" (ESPN's format, always UTC) -> Unix time. 0 on error.
time_t parseIsoUtc(const char* s);
// True once NTP has set the clock.
bool timeIsSet();
// Kickoff in the local time zone: "Today, 7:30 PM", "Sat Dec 19, 1:00 PM".
// With timeKnown=false: "Sat Dec 19, time TBD".
String formatKickoff(time_t t, bool timeKnown);
// Compact countdown for the small cards: "3d 04h", "4h 12m", "12:33".
String formatCountdownShort(long secs);
