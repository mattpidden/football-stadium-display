#pragma once
#include <esp_task_wdt.h>

// Hang recovery: if the main loop stops responding for WATCHDOG_SECS, the
// board restarts by itself (and a new version still on trial rolls back).
// Everything that legitimately waits a long time (for a tap, a download, an
// update) feeds it; touchTapped() does, so every screen waiting for a tap is
// covered.
namespace watchdog {

constexpr int WATCHDOG_SECS = 60;

inline void begin() {
  esp_task_wdt_init(WATCHDOG_SECS, true);  // true: restart, don't just log
  esp_task_wdt_add(nullptr);               // the main loop's task
}
inline void feed() { esp_task_wdt_reset(); }

}  // namespace watchdog
