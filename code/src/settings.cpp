#include "settings.h"

#include <WiFi.h>

#include "demo.h"
#include "fieldcal.h"
#include "logos.h"
#include "picker.h"
#include "touch.h"
#include "ui.h"
#include "wifi_ui.h"

namespace {
TouchPoint waitTap() {
  TouchPoint p;
  while (!touchTapped(p)) delay(5);
  return p;
}

bool sameFavs(const Favs& a, const Favs& b) {
  if (a.count != b.count) return false;
  for (int i = 0; i < a.count; i++) {
    if (a.items[i].kind != b.items[i].kind || strcmp(a.items[i].id, b.items[i].id) != 0) return false;
  }
  return true;
}
}  // namespace

void applyTimezone() {
  int i = loadTzIndex();
  if (i < 0) i = 0;
  configTzTime(TIMEZONES[i].posix, "pool.ntp.org", "time.google.com");
}

void runTimezonePicker(TFT_eSPI& tft, bool allowBack) {
  auto cell = [](int i) {
    return Rect{(int16_t)(12 + (i % 2) * 234), (int16_t)(52 + (i / 2) * 53), 222, 46};
  };
  int current = loadTzIndex();
  tft.fillScreen(col::bg);
  drawHeader(tft, "Choose your time zone", allowBack ? "Back" : nullptr);
  for (int i = 0; i < TIMEZONE_COUNT; i++) {
    drawButton(tft, cell(i), TIMEZONES[i].label, i == current ? col::accent : col::panelHi,
               col::text, 4);
  }
  for (;;) {
    TouchPoint p = waitTap();
    if (allowBack && BACK_BTN.contains(p.x, p.y)) return;
    for (int i = 0; i < TIMEZONE_COUNT; i++) {
      if (cell(i).contains(p.x, p.y)) {
        saveTzIndex(i);
        applyTimezone();
        return;
      }
    }
  }
}

String delayLabel(int secs) {
  if (secs == 0) return "Off";
  if (secs >= 60 && secs % 60 == 0) return String(secs / 60) + " min";
  return String(secs) + " s";
}

// How far behind live the TV is. Live updates are held back by this much.
void runDelayPicker(TFT_eSPI& tft) {
  auto cell = [](int i) {
    return Rect{(int16_t)(12 + (i % 4) * 116), (int16_t)(150 + (i / 4) * 64), 108, 56};
  };
  int current = loadTvDelay();
  tft.fillScreen(col::bg);
  drawHeader(tft, "TV delay", "Back");
  drawWrapped(tft,
              "Holds back live scores, animations and the clock so the display doesn't "
              "spoil plays before you see them. Streams are often 30-60 s behind; cable "
              "and antenna about 5-15 s.",
              SCREEN_W / 2, 56, SCREEN_W - 40, 2, 20, 4, col::muted, col::bg);
  for (int i = 0; i < TV_DELAY_COUNT; i++) {
    drawButton(tft, cell(i), delayLabel(TV_DELAYS[i]).c_str(),
               TV_DELAYS[i] == current ? col::accent : col::panelHi, col::text, 4);
  }
  for (;;) {
    TouchPoint p = waitTap();
    if (BACK_BTN.contains(p.x, p.y)) return;
    for (int i = 0; i < TV_DELAY_COUNT; i++) {
      if (cell(i).contains(p.x, p.y)) {
        saveTvDelay(TV_DELAYS[i]);
        return;
      }
    }
  }
}

bool runSettings(TFT_eSPI& tft, Favs& favs) {
  const Favs before = favs;
  bool logosCleared = false;
  auto cell = [](int i) {
    return Rect{(int16_t)(12 + (i % 2) * 234), (int16_t)(50 + (i / 2) * 53), 222, 46};
  };
  const Rect bTeams = cell(0), bTz = cell(1), bWifi = cell(2), bCal = cell(3);
  const Rect bFlip = cell(4), bLogos = cell(5), bDelay = cell(6), bPreview = cell(7);
  const Rect bField = cell(8), bYards = cell(9);

  for (;;) {
    tft.fillScreen(col::bg);
    drawHeader(tft, "Settings", "Done");
    tft.setTextDatum(MR_DATUM);
    tft.setTextColor(col::muted, col::panel);
    tft.drawString(WiFi.isConnected() ? WiFi.SSID() + "  " + WiFi.localIP().toString()
                                      : String("Wi-Fi not connected"),
                   SCREEN_W - 12, 23, 2);
    drawButton(tft, bTeams, "Change teams", col::panelHi, col::text, 4);
    drawButton(tft, bTz, "Time zone", col::panelHi, col::text, 4);
    drawButton(tft, bWifi, "Wi-Fi network", col::panelHi, col::text, 4);
    drawButton(tft, bCal, "Calibrate touch", col::panelHi, col::text, 4);
    drawButton(tft, bFlip, "Flip screen", col::panelHi, col::text, 4);
    drawButton(tft, bLogos, "Clear logo cache", col::panelHi, col::text, 4);
    String delay = "TV delay: " + delayLabel(loadTvDelay());
    drawButton(tft, bDelay, delay.c_str(), col::panelHi, col::text, 4);
    drawButton(tft, bPreview, "Preview screens", col::accent, col::text, 4);
    drawButton(tft, bField, "Field LEDs", col::panelHi, col::text, 4);
    drawButton(tft, bYards, "Yard lines", col::panelHi, col::text, 4);

    TouchPoint p = waitTap();
    if (BACK_BTN.contains(p.x, p.y)) return logosCleared || !sameFavs(before, favs);
    if (bTeams.contains(p.x, p.y)) runFavouritePicker(tft, favs, true);
    else if (bTz.contains(p.x, p.y)) runTimezonePicker(tft, true);
    else if (bWifi.contains(p.x, p.y)) wifiui::runPicker(tft, true);
    else if (bCal.contains(p.x, p.y)) touchCalibrate(tft);
    else if (bDelay.contains(p.x, p.y)) runDelayPicker(tft);
    else if (bField.contains(p.x, p.y)) runFieldCalibration(tft);
    else if (bYards.contains(p.x, p.y)) runYardCalibration(tft);
    else if (bFlip.contains(p.x, p.y)) {
      int r = tft.getRotation() == 3 ? 1 : 3;  // 180 degrees
      saveRotation(r);
      tft.setRotation(r);
    } else if (bPreview.contains(p.x, p.y)) {
      runPreviewMenu(tft);
    } else if (bLogos.contains(p.x, p.y)) {
      clearLogoCache();
      logosCleared = true;
      showMessage(tft, "Logo cache cleared", "Logos will download again.", col::text);
    }
  }
}
