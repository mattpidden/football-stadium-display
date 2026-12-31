#include "settings.h"

#include "gamepick.h"
#include "night.h"
#include "picks.h"

#include <WiFi.h>

#include "cloud.h"
#include "demo.h"
#include "fieldcal.h"
#include "logos.h"
#include "ota.h"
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
    if (allowBack && BACK_TAP.contains(p.x, p.y)) return;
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
    if (BACK_TAP.contains(p.x, p.y)) return;
    for (int i = 0; i < TV_DELAY_COUNT; i++) {
      if (cell(i).contains(p.x, p.y)) {
        saveTvDelay(TV_DELAYS[i]);
        return;
      }
    }
  }
}

// Field LEDs: the two calibrations.
void runFieldMenu(TFT_eSPI& tft) {
  const Rect bSides{40, 70, 400, 90}, bYards{40, 178, 400, 90};
  for (;;) {
    tft.fillScreen(col::bg);
    drawHeader(tft, "Field LEDs", "Back");
    for (int i = 0; i < 2; i++) {
      const Rect& r = i ? bYards : bSides;
      tft.fillRoundRect(r.x, r.y, r.w, r.h, 10, col::panelHi);
      tft.setTextDatum(MC_DATUM);
      tft.setTextColor(col::text);
      tft.drawString(i ? "Yard lines" : "Strip corners", r.x + r.w / 2, r.y + 32, 4);
      tft.setTextColor(col::muted);
      tft.drawString(i ? "Line the LEDs up with the painted lines" : "Which LEDs are on each side of the field",
                     r.x + r.w / 2, r.y + 64, 2);
    }
    TouchPoint p = waitTap();
    if (BACK_TAP.contains(p.x, p.y)) return;
    if (bSides.contains(p.x, p.y)) runFieldCalibration(tft);
    else if (bYards.contains(p.x, p.y)) runYardCalibration(tft);
  }
}

// Software update: this version, check now, install.
void runUpdateScreen(TFT_eSPI& tft) {
  const Rect bCheck{90, 136, 300, 50}, bInstall{140, 262, 200, 46};
  ota::Release rel;
  bool checked = false;
  for (;;) {
    tft.fillScreen(col::bg);
    drawHeader(tft, "Software update", "Back");
    drawCentered(tft, "This board: version " + String(ota::version()), 70, 4, col::text, col::bg);
    drawWrapped(tft, "Updates install by themselves overnight, when no game is on or coming up.",
                SCREEN_W / 2, 98, SCREEN_W - 60, 2, 17, 2, col::muted, col::bg);
    drawButton(tft, bCheck, "Check for updates", col::panelHi, col::text, 4);
    if (checked) {
      if (!rel.ok) {
        drawWrapped(tft, rel.error, SCREEN_W / 2, 206, SCREEN_W - 40, 2, 18, 3, col::danger, col::bg);
      } else if (rel.newer()) {
        drawCentered(tft, "Version " + String(rel.version) + " is available", 210, 4, col::accent, col::bg);
        if (rel.notes.length())
          drawWrapped(tft, rel.notes, SCREEN_W / 2, 232, SCREEN_W - 40, 2, 15, 1, col::muted, col::bg);
        drawButton(tft, bInstall, "Install now", col::accent, col::text, 4);
      } else {
        drawCentered(tft, "You're up to date (latest is " + rel.tag + ")", 214, 4, col::text, col::bg);
      }
    }
    TouchPoint p = waitTap();
    if (BACK_TAP.contains(p.x, p.y)) return;
    if (bCheck.contains(p.x, p.y)) {
      showLoading(tft, "Calling the front office", "Checking GitHub for updates");
      rel = ota::latest();
      checked = true;
    } else if (checked && rel.newer() && bInstall.contains(p.x, p.y)) {
      String error;
      ota::install(tft, rel, error);  // restarts if it worked
      showMessage(tft, "Update didn't install", error + "\nStill running version " + String(ota::version()) + ".",
                  col::danger);
    }
  }
}

// Developer settings: calibrations and tools most people never need.
// Returns true if the logo cache was cleared.
bool runDeveloperSettings(TFT_eSPI& tft) {
  bool logosCleared = false;
  auto cell = [](int i) {
    return Rect{(int16_t)(12 + (i % 2) * 234), (int16_t)(60 + (i / 2) * 76), 222, 64};
  };
  const Rect bCal = cell(0), bField = cell(1), bPreview = cell(2), bLogos = cell(3), bFlip = cell(4);

  for (;;) {
    tft.fillScreen(col::bg);
    drawHeader(tft, "Developer settings", "Back");
    drawButton(tft, bCal, "Calibrate touch", col::panelHi, col::text, 4);
    drawButton(tft, bField, "Field LEDs", col::panelHi, col::text, 4);
    drawButton(tft, bPreview, "Preview screens", col::panelHi, col::text, 4);
    drawButton(tft, bLogos, "Clear logo cache", col::panelHi, col::text, 4);
    drawButton(tft, bFlip, "Flip screen", col::panelHi, col::text, 4);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(col::muted, col::bg);
    tft.drawString("Version " + String(ota::version()), 357, 244, 2);

    TouchPoint p = waitTap();
    if (BACK_TAP.contains(p.x, p.y)) return logosCleared;
    if (bCal.contains(p.x, p.y)) touchCalibrate(tft);
    else if (bField.contains(p.x, p.y)) runFieldMenu(tft);
    else if (bPreview.contains(p.x, p.y)) runPreviewMenu(tft);
    else if (bFlip.contains(p.x, p.y)) {
      int r = tft.getRotation() == 3 ? 1 : 3;  // 180 degrees
      saveRotation(r);
      tft.setRotation(r);
    } else if (bLogos.contains(p.x, p.y)) {
      clearLogoCache();
      logosCleared = true;
      showMessage(tft, "Logo cache cleared", "Logos will download again.", col::text);
    }
  }
}

bool runSettings(TFT_eSPI& tft, Favs& favs) {
  const Favs before = favs;
  bool logosCleared = false;
  auto cell = [](int i) {
    return Rect{(int16_t)(12 + (i % 2) * 234), (int16_t)(104 + (i / 2) * 53), 222, 46};
  };
  const Rect bName{12, 51, 456, 46};
  const Rect bTeams = cell(0), bGames = cell(1), bWifi = cell(2), bTz = cell(3);
  const Rect bDelay = cell(4), bNight = cell(5), bUpdate = cell(6), bDev = cell(7);

  for (;;) {
    tft.fillScreen(col::bg);
    drawHeader(tft, "Settings", "Done");
    tft.setTextDatum(MR_DATUM);
    tft.setTextColor(col::muted, col::panel);
    tft.drawString(WiFi.isConnected() ? WiFi.SSID() + "  " + WiFi.localIP().toString()
                                      : String("Wi-Fi not connected"),
                   SCREEN_W - 12, 23, 2);
    // This display's name (also shown online) and its chip ID.
    tft.fillRoundRect(bName.x, bName.y, bName.w, bName.h, 8, col::panelHi);
    tft.setTextDatum(MR_DATUM);
    tft.setTextColor(col::muted, col::panelHi);
    tft.drawString("ID " + cloud::chipId(), bName.x + bName.w - 12, bName.y + 24, 2);
    tft.setTextDatum(ML_DATUM);
    tft.setTextColor(col::text, col::panelHi);
    tft.drawString(fitText(tft, "Name: " + cloud::name(), 310, 4), bName.x + 14, bName.y + 24, 4);
    drawButton(tft, bTeams, "Change teams", col::accent, col::text, 4);
    String games = "Add game";
    if (!picks::all().empty()) games += " (" + String(picks::all().size()) + ")";
    drawButton(tft, bGames, games.c_str(), col::accent, col::text, 4);
    drawButton(tft, bWifi, "Wi-Fi network", col::panelHi, col::text, 4);
    drawButton(tft, bTz, "Time zone", col::panelHi, col::text, 4);
    String delay = "TV delay: " + delayLabel(loadTvDelay());
    drawButton(tft, bDelay, delay.c_str(), col::panelHi, col::text, 4);
    String nl = "Screen & night";
    drawButton(tft, bNight, fitText(tft, nl, bNight.w - 16, 4).c_str(), col::panelHi, col::text, 4);
    drawButton(tft, bUpdate, "Software update", col::panelHi, col::text, 4);
    drawButton(tft, bDev, "Developer", col::panel, col::muted, 4);

    TouchPoint p = waitTap();
    if (BACK_TAP.contains(p.x, p.y)) return logosCleared || !sameFavs(before, favs);
    if (bName.contains(p.x, p.y)) {
      String n = cloud::name();
      if (wifiui::editText(tft, "Name this display", "Name", cloud::MAX_NAME, n)) cloud::setName(n);
    } else if (bTeams.contains(p.x, p.y)) runFavouritePicker(tft, favs, true);
    else if (bGames.contains(p.x, p.y)) {
      gamepick::run(tft);
      return logosCleared || !sameFavs(before, favs);  // Done goes to the home page
    }
    else if (bTz.contains(p.x, p.y)) runTimezonePicker(tft, true);
    else if (bWifi.contains(p.x, p.y)) wifiui::runPicker(tft, true);
    else if (bDelay.contains(p.x, p.y)) runDelayPicker(tft);
    else if (bNight.contains(p.x, p.y)) night::runSettings(tft);
    else if (bUpdate.contains(p.x, p.y)) runUpdateScreen(tft);
    else if (bDev.contains(p.x, p.y)) logosCleared |= runDeveloperSettings(tft);
  }
}
