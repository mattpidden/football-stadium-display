#include "busy.h"

#include <math.h>

namespace busy {
namespace {

constexpr int SZ = 30;                      // spinner box, px
constexpr int X = 480 - SZ - 6, Y = 320 - SZ - 6;
constexpr uint32_t SHOW_AFTER_MS = 1500;
constexpr uint32_t FRAME_MS = 90;
constexpr int DOTS = 8;

TFT_eSPI* gTft = nullptr;
volatile bool busyFlag = false;   // set by the main loop
bool shown = false;               // the spinner is on screen (guarded by lock)
SemaphoreHandle_t lock = nullptr;
volatile uint32_t startedAt = 0;
uint16_t under[SZ * SZ];

void drawFrame(int step) {
  TFT_eSPI& t = *gTft;
  t.fillRoundRect(X, Y, SZ, SZ, 8, 0x18E3);  // dark grey, shows on any screen
  const int cx = X + SZ / 2, cy = Y + SZ / 2, r = 9;
  for (int i = 0; i < DOTS; i++) {
    int age = (step - i + DOTS) % DOTS;  // 0 = the leading dot
    uint8_t v = age == 0 ? 255 : age < 4 ? 200 - age * 45 : 50;
    float a = i * 2 * PI / DOTS;
    t.fillCircle(cx + (int)roundf(r * cosf(a)), cy + (int)roundf(r * sinf(a)), age == 0 ? 3 : 2,
                 t.color565(v, v, v));
  }
}

void task(void*) {
  int step = 0;
  for (;;) {
    // Only ever draws while the main loop is inside a download (busyFlag,
    // checked under the lock that end() takes before the loop draws again).
    xSemaphoreTake(lock, portMAX_DELAY);
    if (busyFlag && millis() - startedAt >= SHOW_AFTER_MS) {
      if (!shown) {
        gTft->readRect(X, Y, SZ, SZ, under);
        shown = true;
      }
      drawFrame(step++);
    }
    bool on = shown;
    xSemaphoreGive(lock);
    vTaskDelay(pdMS_TO_TICKS(on ? FRAME_MS : 50));
  }
}

}  // namespace

void begin(TFT_eSPI& tft) {
  gTft = &tft;
  lock = xSemaphoreCreateMutex();
  // Same core as the main loop: it only runs while the loop is blocked
  // waiting on the network, so the two never draw at once.
  xTaskCreatePinnedToCore(task, "busy", 3072, nullptr, 1, nullptr, 1);
}

void start() {
  if (!gTft || busyFlag) return;
  startedAt = millis();
  busyFlag = true;
}

void end() {
  if (!busyFlag) return;
  xSemaphoreTake(lock, portMAX_DELAY);  // waits out a frame being drawn
  busyFlag = false;
  if (shown) {
    gTft->pushRect(X, Y, SZ, SZ, under);  // exactly as it was
    shown = false;
  }
  xSemaphoreGive(lock);
}

}  // namespace busy
