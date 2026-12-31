#include "memguard.h"

#include <Arduino.h>
#include <esp_heap_caps.h>

#include <atomic>

#include "ota.h"

namespace memguard {
namespace {
constexpr uint32_t CHECK_MS = 60000;
// Enough for a secure download, or for decoding a picture (one 45 KB block).
constexpr uint32_t LOW_FREE = 70 * 1024, LOW_BLOCK = 50 * 1024;
// Hardly anything works below this.
constexpr uint32_t CRITICAL_FREE = 45 * 1024, CRITICAL_BLOCK = 20 * 1024;
constexpr int CHECKS_IN_A_ROW = 5;
// So that it can never end up restarting over and over.
constexpr uint32_t MIN_UPTIME_MS = 60 * 60000;

uint32_t checkedAt = 0, loggedAt = 0;
int low = 0, critical = 0;
std::atomic<uint32_t> refused{0};  // requests for memory that couldn't be met

void onRefused(size_t, uint32_t, const char*) { refused++; }
}  // namespace

void begin() { heap_caps_register_failed_alloc_callback(onRefused); }

void tick(bool quiet) {
  if (millis() - checkedAt < CHECK_MS) return;
  checkedAt = millis();
  const uint32_t space = ESP.getFreeHeap(), block = ESP.getMaxAllocHeap();
  low = space < LOW_FREE || block < LOW_BLOCK ? low + 1 : 0;
  critical = space < CRITICAL_FREE || block < CRITICAL_BLOCK ? critical + 1 : 0;
  if (low || millis() - loggedAt >= 60 * 60000) {
    loggedAt = millis();
    Serial.printf("[memory] free %u, largest block %u, lowest ever %u, refused %u\n", space, block,
                  ESP.getMinFreeHeap(), (unsigned)refused);
  }
  // Low: wait for a time with no game. Critical: the live view can't be
  // updating any more, so a restart (which comes back to the game) is better.
  const bool restart = (quiet && low >= CHECKS_IN_A_ROW) || critical >= CHECKS_IN_A_ROW;
  // A new version on trial would be undone by a restart.
  if (!restart || millis() < MIN_UPTIME_MS || ota::onTrial()) return;
  Serial.println("[memory] running low: restarting");
  Serial.flush();
  ESP.restart();
}

}  // namespace memguard
