#include "touch.h"
#include <Preferences.h>
#include "ui.h"

namespace {
TFT_eSPI* gTft = nullptr;
int calRotation = 1;  // rotation the saved calibration was taken in
bool wasDown = false;
uint32_t lastDownMs = 0;
constexpr uint16_t PRESS_Z = 600;  // XPT2046 pressure threshold
}  // namespace

void touchCalibrate(TFT_eSPI& tft) {
  uint16_t cal[5];
  tft.fillScreen(col::bg);
  drawCentered(tft, "Touch calibration", 130, 4, col::text, col::bg);
  drawCentered(tft, "Tap the tip of each arrow as it appears", 170, 2,
               col::muted, col::bg);
  tft.calibrateTouch(cal, TFT_MAGENTA, col::bg, 15);
  tft.setTouch(cal);

  Preferences prefs;
  prefs.begin("touch", false);
  prefs.putBytes("cal", cal, sizeof(cal));
  prefs.putInt("rot", tft.getRotation());
  prefs.end();
  calRotation = tft.getRotation();

  // Wait for the finger to lift so the last tap doesn't hit the next screen.
  while (tft.getTouchRawZ() > PRESS_Z) delay(10);
  wasDown = false;
}

void touchBegin(TFT_eSPI& tft) {
  gTft = &tft;
  uint16_t cal[5];
  bool have = false;

  Preferences prefs;
  if (prefs.begin("touch", true)) {
    if (prefs.getBytesLength("cal") == sizeof(cal)) {
      prefs.getBytes("cal", cal, sizeof(cal));
      calRotation = prefs.getInt("rot", 1);  // older saves were taken at rotation 1
      have = true;
    }
    prefs.end();
  }

  bool heldAtBoot = tft.getTouchRawZ() > PRESS_Z;
  if (!have || heldAtBoot) {
    touchCalibrate(tft);
  } else {
    tft.setTouch(cal);
  }
}

bool touchTapped(TouchPoint& p) {
  uint16_t x, y;
  bool down = gTft->getTouch(&x, &y, PRESS_Z);
  uint32_t now = millis();
  if (down) {
    lastDownMs = now;
    if (!wasDown) {
      wasDown = true;
      // Screen flipped 180 since calibrating: mirror both axes.
      if (gTft->getRotation() != calRotation) {
        x = gTft->width() - 1 - x;
        y = gTft->height() - 1 - y;
      }
      p = {(int16_t)x, (int16_t)y};
      return true;
    }
  } else if (wasDown && now - lastDownMs > 80) {
    // Resistive panels flicker; only treat as released after 80 ms.
    wasDown = false;
  }
  return false;
}
