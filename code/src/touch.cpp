#include "touch.h"
#include "watchdog.h"
#include <Preferences.h>
#include "console.h"
#include "ui.h"

namespace {
TFT_eSPI* gTft = nullptr;
int calRotation = 1;  // rotation the saved calibration was taken in
bool wasDown = false;
uint32_t lastDownMs = 0;
constexpr uint16_t PRESS_Z = 600;  // XPT2046 pressure threshold
}  // namespace

namespace {

// Averaged raw reading of one press (waits for the press, then the release).
void readPress(TFT_eSPI& tft, uint16_t& rx, uint16_t& ry) {
  for (;;) {
    while (tft.getTouchRawZ() < PRESS_Z) { watchdog::feed(); delay(5); }
    delay(40);  // let the finger settle
    uint32_t sx = 0, sy = 0;
    int n = 0;
    for (int i = 0; i < 24; i++) {
      uint16_t x, y;
      if (tft.getTouchRawZ() >= PRESS_Z) {
        tft.getTouchRaw(&x, &y);
        sx += x, sy += y, n++;
      }
      delay(4);
    }
    uint32_t up = millis();
    while (millis() - up < 120) {  // released for 120 ms
      if (tft.getTouchRawZ() >= PRESS_Z) up = millis();
      delay(5);
    }
    if (n >= 12) {
      rx = sx / n, ry = sy / n;
      return;
    }
  }
}

void drawTarget(TFT_eSPI& tft, int x, int y, uint16_t c) {
  tft.drawCircle(x, y, 14, c);
  tft.drawCircle(x, y, 15, c);
  tft.fillCircle(x, y, 4, c);
  tft.drawFastHLine(x - 24, y, 48, c);
  tft.drawFastVLine(x, y - 24, 48, c);
}

// From raw readings at two screen positions (p1 < p2, pixels), extrapolate
// the raw values at the screen edges 0 and size, in TFT_eSPI's format:
// offset, span, inverted.
void axisCal(float r1, float r2, int p1, int p2, int size, uint16_t& off, uint16_t& span,
             bool& inv) {
  float perPx = (r2 - r1) / (p2 - p1);
  float at0 = r1 - perPx * p1, atEnd = r2 + perPx * (size - p2);
  inv = atEnd < at0;
  float lo = constrain(min(at0, atEnd), 1.0f, 4095.0f), hi = constrain(max(at0, atEnd), 1.0f, 4095.0f);
  off = (uint16_t)lo;
  span = (uint16_t)max(1.0f, hi - lo);
}

}  // namespace

// Four targets inset from the corners (the very corners of a resistive panel
// are hard to press and the least accurate); the edges are extrapolated.
void touchCalibrate(TFT_eSPI& tft) {
  const int W = tft.width(), H = tft.height(), IN = 40;
  const int px[4] = {IN, W - IN, IN, W - IN}, py[4] = {IN, IN, H - IN, H - IN};
  for (;;) {
    uint16_t rx[4], ry[4];
    for (int i = 0; i < 4; i++) {
      tft.fillScreen(col::bg);
      drawCentered(tft, "Touch calibration", 130, 4, col::text, col::bg);
      drawCentered(tft, "Tap the centre of the target (" + String(i + 1) + " of 4)", 170, 2,
                   col::muted, col::bg);
      drawCentered(tft, "A fingernail or stylus works best", 192, 2, col::muted, col::bg);
      drawTarget(tft, px[i], py[i], col::accent);
      readPress(tft, rx[i], ry[i]);
      drawTarget(tft, px[i], py[i], col::panelHi);
    }

    // Which raw axis follows the screen's x? (TL -> TR moves along x.)
    bool rotate = abs((int)ry[1] - (int)ry[0]) > abs((int)rx[1] - (int)rx[0]);
    const uint16_t* ax = rotate ? ry : rx;  // raw values that follow screen x
    const uint16_t* ay = rotate ? rx : ry;  // ... and screen y
    uint16_t cal[5];
    bool invX, invY;
    axisCal((ax[0] + ax[2]) / 2.0f, (ax[1] + ax[3]) / 2.0f, IN, W - IN, W, cal[0], cal[1], invX);
    axisCal((ay[0] + ay[1]) / 2.0f, (ay[2] + ay[3]) / 2.0f, IN, H - IN, H, cal[2], cal[3], invY);
    cal[4] = (rotate ? 1 : 0) | (invX ? 2 : 0) | (invY ? 4 : 0);
    tft.setTouch(cal);
    Serial.printf("[touch] cal %u %u %u %u %u\n", cal[0], cal[1], cal[2], cal[3], cal[4]);

    // Try it out: dots where you tap. Done saves, Redo starts again.
    const Rect redo{(int16_t)(W / 2 - 150), (int16_t)(H - 70), 140, 48};
    const Rect done{(int16_t)(W / 2 + 10), (int16_t)(H - 70), 140, 48};
    tft.fillScreen(col::bg);
    drawCentered(tft, "Tap around to test", 40, 4, col::text, col::bg);
    drawCentered(tft, "Dots should land under your finger", 72, 2, col::muted, col::bg);
    drawButton(tft, redo, "Redo", col::panelHi, col::text, 4);
    drawButton(tft, done, "Done", col::accent, col::text, 4);
    bool ok = false;
    for (;;) {
      while (tft.getTouchRawZ() < PRESS_Z) { watchdog::feed(); delay(5); }
      uint16_t x, y;
      bool got = tft.getTouch(&x, &y, PRESS_Z);
      uint32_t up = millis();
      while (millis() - up < 100) {
        if (tft.getTouchRawZ() >= PRESS_Z) up = millis();
        delay(5);
      }
      if (!got) continue;
      if (done.contains(x, y)) { ok = true; break; }
      if (redo.contains(x, y)) break;
      tft.fillCircle(x, y, 4, col::gold);
    }
    if (!ok) continue;

    Preferences prefs;
    prefs.begin("touch", false);
    prefs.putBytes("cal", cal, sizeof(cal));
    prefs.putInt("rot", tft.getRotation());
    prefs.end();
    calRotation = tft.getRotation();
    wasDown = false;
    return;
  }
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
  watchdog::feed();  // every screen waiting for a tap comes through here
  // Serial console runs from here so it works in every screen's loop.
  consolePoll();
  if (consoleTakeTap(p.x, p.y)) return true;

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
