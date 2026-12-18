#include "settings.h"

#include <WiFi.h>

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

void runSettings(TFT_eSPI& tft, Favs& favs) {
  const Rect bTeams{12, 54, 222, 78}, bTz{246, 54, 222, 78};
  const Rect bWifi{12, 140, 222, 78}, bCal{246, 140, 222, 78};
  const Rect bFlip{12, 226, 222, 78}, bLogos{246, 226, 222, 78};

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

    TouchPoint p = waitTap();
    if (BACK_BTN.contains(p.x, p.y)) return;
    if (bTeams.contains(p.x, p.y)) runFavouritePicker(tft, favs, true);
    else if (bTz.contains(p.x, p.y)) runTimezonePicker(tft, true);
    else if (bWifi.contains(p.x, p.y)) wifiui::runPicker(tft, true);
    else if (bCal.contains(p.x, p.y)) touchCalibrate(tft);
    else if (bFlip.contains(p.x, p.y)) {
      int r = tft.getRotation() == 3 ? 1 : 3;  // 180 degrees
      saveRotation(r);
      tft.setRotation(r);
    } else if (bLogos.contains(p.x, p.y)) {
      clearLogoCache();
      showMessage(tft, "Logo cache cleared", "Logos will download again.", col::text);
    }
  }
}
