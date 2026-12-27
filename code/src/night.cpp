#include "night.h"

#include <Preferences.h>
#include <time.h>

#include "leds.h"
#include "time_util.h"
#include "touch.h"
#include "ui.h"

namespace night {
namespace {

constexpr int BL_CHANNEL = 7;  // LEDC channel for the backlight
constexpr uint8_t DAY_LEVELS[DAY_LEVEL_COUNT] = {60, 120, 185, 255};  // 25-100%
const char* const DAY_NAMES[DAY_LEVEL_COUNT] = {"25%", "50%", "75%", "100%"};
constexpr uint8_t BL_DIM = 12, BL_LOW = 40;
constexpr uint32_t WAKE_MS = 2 * 60 * 1000;
constexpr uint8_t FAINT_LEVEL = 1;  // of 255

Settings cur;
bool loaded = false;
bool asleep = false;      // night look on
uint32_t wokeAt = 0;
bool awake = false;       // tapped awake (screen bright) while asleep
uint8_t shownBl = 255;
uint32_t checkedAt = 0;
bool inHoursCache = false;

void setBacklight(uint8_t v) {
  if (v == shownBl) return;
  shownBl = v;
  ledcWrite(BL_CHANNEL, v);
}

bool inHours() {
  if (!cur.on || cur.from == cur.to || !timeIsSet()) return false;
  time_t t = time(nullptr);
  struct tm k;
  localtime_r(&t, &k);
  int h = k.tm_hour;
  return cur.from < cur.to ? (h >= cur.from && h < cur.to) : (h >= cur.from || h < cur.to);
}

uint8_t dayLevel() { return DAY_LEVELS[min<int>(cur.day, DAY_LEVEL_COUNT - 1)]; }

void apply() {
  leds::setNight(asleep ? (cur.faint ? FAINT_LEVEL : 0) : -1);
  uint8_t bl = dayLevel();
  if (asleep && !awake) {
    switch (cur.screen) {
      case Screen::Off: bl = 0; break;
      case Screen::Dim: bl = BL_DIM; break;
      case Screen::Low: bl = min(BL_LOW, bl); break;
      case Screen::Normal: break;
    }
  }
  setBacklight(bl);
}

}  // namespace

Settings load() {
  Settings s;
  Preferences p;
  if (p.begin("night", true)) {
    s.on = p.getBool("on", s.on);
    s.from = constrain(p.getUChar("from", s.from), 0, 23);
    s.to = constrain(p.getUChar("to", s.to), 0, 23);
    s.faint = p.getBool("faint", s.faint);
    s.screen = (Screen)constrain(p.getUChar("screen", (uint8_t)s.screen), 0, 3);
    s.day = constrain(p.getUChar("day", s.day), 0, DAY_LEVEL_COUNT - 1);
    p.end();
  }
  return s;
}

void save(const Settings& s) {
  Preferences p;
  p.begin("night", false);
  p.putBool("on", s.on);
  p.putUChar("from", s.from);
  p.putUChar("to", s.to);
  p.putBool("faint", s.faint);
  p.putUChar("screen", (uint8_t)s.screen);
  p.putUChar("day", s.day);
  p.end();
  cur = s;
  checkedAt = 0;  // re-check the hours now
}

void begin() {
  cur = load();
  loaded = true;
  ledcSetup(BL_CHANNEL, 5000, 8);
  ledcAttachPin(TFT_BL, BL_CHANNEL);
  shownBl = 0;
  setBacklight(dayLevel());
}

void update(bool quiet) {
  if (!loaded) return;
  if (checkedAt == 0 || millis() - checkedAt >= 1000) {
    checkedAt = millis() | 1;
    inHoursCache = inHours();
  }
  bool want = inHoursCache && quiet;
  if (want != asleep) {
    asleep = want;
    awake = false;
    Serial.printf("[night] %s\n", asleep ? "asleep" : "awake");
  }
  if (awake && millis() - wokeAt >= WAKE_MS) awake = false;
  apply();
}

bool wakeTap() {
  if (!asleep || awake || cur.screen == Screen::Normal) {
    if (awake) wokeAt = millis();  // still using it: stay bright
    return false;
  }
  awake = true;
  wokeAt = millis();
  apply();
  return true;
}

void poke() {
  if (asleep) {
    awake = true;
    wokeAt = millis();
  }
}

String hourLabel(int h) {
  int h12 = h % 12 == 0 ? 12 : h % 12;
  return String(h12) + (h < 12 ? " AM" : " PM");
}

void runSettings(TFT_eSPI& tft) {
  Settings s = load();
  constexpr int LX = 16;
  auto row = [](int r) { return (int16_t)(46 + r * 43); };
  auto four = [&](int r, int i) { return Rect{(int16_t)(196 + i * 71), row(r), 65, 38}; };
  auto two = [&](int r, int i) { return Rect{(int16_t)(258 + i * 110), row(r), 102, 38}; };
  const Rect fromM{258, row(2), 48, 38}, fromP{424, row(2), 48, 38};
  const Rect toM{258, row(3), 48, 38}, toP{424, row(3), 48, 38};
  // Night screen buttons, darkest first.
  const Screen nightOrder[4] = {Screen::Off, Screen::Dim, Screen::Low, Screen::Normal};
  const char* nightNames[4] = {"Off", "Dim", "Low", "Day"};

  for (;;) {
    tft.fillScreen(col::bg);
    drawHeader(tft, "Screen & night", "Back");
    auto label = [&](int r, const char* t, bool lit) {
      tft.setTextDatum(ML_DATUM);
      tft.setTextColor(lit ? col::text : col::muted, col::bg);
      tft.drawString(t, LX, row(r) + 20, 4);
    };
    auto choice = [&](const Rect& r, const char* t, bool sel, bool lit) {
      drawButton(tft, r, t, sel ? (lit ? col::accent : col::panelHi) : col::panel,
                 lit ? col::text : col::muted, tft.textWidth(t, 4) <= r.w - 8 ? 4 : 2);
    };
    label(0, "Brightness", true);
    for (int i = 0; i < DAY_LEVEL_COUNT; i++) choice(four(0, i), DAY_NAMES[i], s.day == i, true);

    label(1, "Night mode", true);
    choice(two(1, 0), "On", s.on, true);
    choice(two(1, 1), "Off", !s.on, true);
    label(2, "Starts", s.on);
    label(3, "Ends", s.on);
    for (int r = 2; r <= 3; r++) {
      drawButton(tft, r == 2 ? fromM : toM, "-", col::panelHi, col::text, 4);
      drawButton(tft, r == 2 ? fromP : toP, "+", col::panelHi, col::text, 4);
      tft.setTextDatum(MC_DATUM);
      tft.setTextColor(s.on ? col::text : col::muted, col::bg);
      tft.drawString(hourLabel(r == 2 ? s.from : s.to), 365, row(r) + 20, 4);
    }
    label(4, "Night lights", s.on);
    choice(two(4, 0), "Off", !s.faint, s.on);
    choice(two(4, 1), "Faint", s.faint, s.on);
    label(5, "Night screen", s.on);
    for (int i = 0; i < 4; i++) choice(four(5, i), nightNames[i], s.screen == nightOrder[i], s.on);
    drawCentered(tft, "Games still show as normal at night. Tap to wake the screen.", 311, 2,
                 col::muted, col::bg);

    TouchPoint p;
    while (!touchTapped(p)) delay(10);
    if (BACK_TAP.contains(p.x, p.y)) {
      save(s);
      return;
    }
    for (int i = 0; i < DAY_LEVEL_COUNT; i++) {
      if (four(0, i).contains(p.x, p.y)) {
        s.day = i;
        cur.day = i;  // try it right away
        apply();
      }
    }
    if (two(1, 0).contains(p.x, p.y)) s.on = true;
    else if (two(1, 1).contains(p.x, p.y)) s.on = false;
    else if (fromM.contains(p.x, p.y)) s.from = (s.from + 23) % 24;
    else if (fromP.contains(p.x, p.y)) s.from = (s.from + 1) % 24;
    else if (toM.contains(p.x, p.y)) s.to = (s.to + 23) % 24;
    else if (toP.contains(p.x, p.y)) s.to = (s.to + 1) % 24;
    else if (two(4, 0).contains(p.x, p.y)) s.faint = false;
    else if (two(4, 1).contains(p.x, p.y)) s.faint = true;
    else
      for (int i = 0; i < 4; i++)
        if (four(5, i).contains(p.x, p.y)) s.screen = nightOrder[i];
  }
}

}  // namespace night
