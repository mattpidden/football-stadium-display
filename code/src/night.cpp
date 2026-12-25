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
constexpr uint8_t BL_FULL = 255, BL_DIM = 12;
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

void apply() {
  leds::setNight(asleep ? (cur.faint ? FAINT_LEVEL : 0) : -1);
  uint8_t bl = BL_FULL;
  if (asleep && !awake) bl = cur.screen == Screen::Off ? 0 : cur.screen == Screen::Dim ? BL_DIM : BL_FULL;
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
    s.screen = (Screen)constrain(p.getUChar("screen", (uint8_t)s.screen), 0, 2);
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
  setBacklight(BL_FULL);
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
  constexpr int LX = 20;
  auto row = [](int r) { return (int16_t)(52 + r * 50); };
  const Rect onB{260, row(0), 100, 40}, offB{370, row(0), 100, 40};
  const Rect fromM{260, row(1), 50, 40}, fromP{420, row(1), 50, 40};
  const Rect toM{260, row(2), 50, 40}, toP{420, row(2), 50, 40};
  const Rect lOff{260, row(3), 100, 40}, lFaint{370, row(3), 100, 40};
  const Rect sB[3] = {{206, row(4), 84, 40}, {296, row(4), 84, 40}, {386, row(4), 84, 40}};
  const char* sNames[3] = {"Normal", "Dim", "Off"};

  for (;;) {
    tft.fillScreen(col::bg);
    drawHeader(tft, "Night mode", "Back");
    auto label = [&](int r, const char* t) {
      tft.setTextDatum(ML_DATUM);
      tft.setTextColor(s.on || r == 0 ? col::text : col::muted, col::bg);
      tft.drawString(t, LX, row(r) + 21, 4);
    };
    label(0, "Night mode");
    drawButton(tft, onB, "On", s.on ? col::accent : col::panelHi, col::text, 4);
    drawButton(tft, offB, "Off", s.on ? col::panelHi : col::accent, col::text, 4);
    label(1, "Starts");
    label(2, "Ends");
    for (int r = 1; r <= 2; r++) {
      const Rect& m = r == 1 ? fromM : toM;
      const Rect& p = r == 1 ? fromP : toP;
      drawButton(tft, m, "-", col::panelHi, col::text, 4);
      drawButton(tft, p, "+", col::panelHi, col::text, 4);
      tft.setTextDatum(MC_DATUM);
      tft.setTextColor(s.on ? col::text : col::muted, col::bg);
      tft.drawString(hourLabel(r == 1 ? s.from : s.to), 365, row(r) + 21, 4);
    }
    label(3, "Stadium lights");
    drawButton(tft, lOff, "Off", !s.faint ? col::accent : col::panelHi, col::text, 4);
    drawButton(tft, lFaint, "Faint", s.faint ? col::accent : col::panelHi, col::text, 4);
    label(4, "Screen");
    for (int i = 0; i < 3; i++) {
      drawButton(tft, sB[i], sNames[i], (int)s.screen == i ? col::accent : col::panelHi, col::text, 2);
    }
    drawCentered(tft, "Games still show as normal. Tap the screen to wake it.", 306, 2, col::muted,
                 col::bg);

    TouchPoint p;
    while (!touchTapped(p)) delay(10);
    if (BACK_TAP.contains(p.x, p.y)) {
      save(s);
      return;
    }
    if (onB.contains(p.x, p.y)) s.on = true;
    else if (offB.contains(p.x, p.y)) s.on = false;
    else if (fromM.contains(p.x, p.y)) s.from = (s.from + 23) % 24;
    else if (fromP.contains(p.x, p.y)) s.from = (s.from + 1) % 24;
    else if (toM.contains(p.x, p.y)) s.to = (s.to + 23) % 24;
    else if (toP.contains(p.x, p.y)) s.to = (s.to + 1) % 24;
    else if (lOff.contains(p.x, p.y)) s.faint = false;
    else if (lFaint.contains(p.x, p.y)) s.faint = true;
    else
      for (int i = 0; i < 3; i++)
        if (sB[i].contains(p.x, p.y)) s.screen = (Screen)i;
  }
}

}  // namespace night
