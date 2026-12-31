#include "leds.h"

#include <FastLED.h>
#include <Preferences.h>

namespace leds {
namespace {

constexpr int FIELD_PIN = 32, STAND_PIN = 25;
constexpr int FIELD_LEDS = FIELD_MAX;  // cut shorter: driving the missing ones is harmless
constexpr int STAND_LEDS = 180;
constexpr uint8_t FIELD_LEVEL = 40;   // field white during a game, of 255
constexpr uint8_t IDLE_LEVEL = 10;    // field white with no game on
constexpr uint8_t STAND_IDLE_LEVEL = 10;  // stand white with no game on: lights the inside
constexpr uint8_t FIELD_FX_LEVEL = 200;  // field animations
constexpr uint8_t STAND_LEVEL = 200;  // cap on the stand's brightness, of 255
constexpr uint8_t BASE_LEVEL = 110;   // the resting team colours are dimmer than effects
constexpr uint32_t MAX_MA = 3000;     // FastLED dims everything to stay under this
constexpr uint32_t FRAME_MS = 16;

volatile int16_t nightLevel = -1;  // night mode's idle level, -1 = normal
CRGB field[FIELD_LEDS];
CRGB stand[STAND_LEDS];
CRGB scene[STAND_LEDS];  // the stand's picture before the brightness cap (Sparkle builds on it)

struct State {
  Fx fx = Fx::Off;
  uint16_t a = 0, b = 0, period = 0;
  bool rev = false;
  uint32_t start = 0;
  bool same(const State& o) const {
    return fx == o.fx && a == o.a && b == o.b && period == o.period && rev == o.rev;
  }
};

portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
State baseState, effect;
bool effectOn = false;
bool fieldMask[FIELD_LEDS];  // LEDs that are on a side (lit white normally)
uint32_t preview[FIELD_LEDS];
bool previewOn = false;
FieldMap gMap;
bool gCalibrated = false;
YardMap gYards;
bool gYardsOn = false;

// ---- field state ----
enum class FieldMode : uint8_t { Idle, Game };
FieldMode fieldMode = FieldMode::Idle;
FieldSit sit;                      // target situation
float curScrim = -1, curFirst = -1;  // where the markers are drawn (they slide)
// Drive memory, for the touchdown replay.
bool haveScrim = false, haveDrive = false;
float lastScrim = 60, driveStart = 60;
int8_t lastDir = 0, driveDir = 0;
struct FState {
  FieldFx fx = FieldFx::Party;
  uint16_t a = 0, b = 0, period = 0;
  int8_t dir = 0;
  float from = 0;
  uint32_t start = 0;
};
FState fEffect;
bool fieldFxOn = false;

// Field geometry from the calibration. Sideline A runs from yard 0 to 120 in
// strip order, sideline B from 120 back to 0.
struct Geo {
  int lo = 0, hi = FIELD_MAX - 1;  // the strip's used LEDs
  int a0 = 0, a1 = 0, b0 = 0, b1 = 0;  // sidelines (first, last LED)
  int e120 = 0, e0 = 0;  // end-line sides at yard 120 and yard 0
  // The strip's LEDs are evenly spaced, so both sidelines are the same number
  // of LED steps long, corner to corner. A sideline with fewer LEDs doesn't
  // reach the corners (the end lines' LEDs sit there): it's padded by the
  // missing steps, half at each end, so the two sides line up.
  float span = 1, padA = 0, padB = 0;
  int sideA = TOP, sideB = BOTTOM;
} geo;

// Where yard y falls on a sideline, as a (fractional) LED number.
// From the yard-line calibration: straight between painted lines, and the
// end zones continue the spacing of the nearest 10 yards.
float interp(const int16_t* L, float y) {
  float k = (constrain(y, 0.0f, 120.0f) - 10) / 10;
  int i = constrain((int)floorf(k), 0, YARD_LINES - 2);
  return L[i] + (L[i + 1] - L[i]) * (k - i);
}
// From the corners only: evenly spread, the shorter sideline padded.
float evenPos(const Geo& g, int sideline, float y) {
  y = constrain(y, 0.0f, 120.0f);
  return sideline == 0 ? g.a0 - g.padA + y / 120 * g.span
                       : g.b0 - g.padB + (120 - y) / 120 * g.span;
}

void computeGeo(const FieldMap& m) {
  using namespace std;
  auto len = [&](int s) { return m.last[s] - m.first[s]; };
  Geo g;
  g.lo = FIELD_MAX, g.hi = 0;
  for (int s = 0; s < SIDES; s++) g.lo = min<int>(g.lo, m.first[s]), g.hi = max<int>(g.hi, m.last[s]);
  // The sidelines are the two long sides.
  int a = len(TOP) + len(BOTTOM) >= len(LEFT) + len(RIGHT) ? TOP : RIGHT;
  int b = (a + 2) % SIDES;
  g.a0 = m.first[a], g.a1 = m.last[a], g.b0 = m.first[b], g.b1 = m.last[b];
  g.e120 = (a + 1) % SIDES, g.e0 = (a + 3) % SIDES;
  int spanA = g.a1 - g.a0, spanB = g.b1 - g.b0;
  g.span = max(1, max(spanA, spanB));
  g.padA = (g.span - spanA) / 2, g.padB = (g.span - spanB) / 2;
  g.sideA = a, g.sideB = b;
  geo = g;
}


void applyMask(const FieldMap& m, bool calibrated) {
  bool mask[FIELD_LEDS];
  for (int i = 0; i < FIELD_LEDS; i++) mask[i] = !calibrated;
  if (calibrated)
    for (int s = 0; s < SIDES; s++)
      for (int i = max<int>(0, m.first[s]); i <= min<int>(FIELD_LEDS - 1, m.last[s]); i++)
        mask[i] = true;
  portENTER_CRITICAL(&mux);
  memcpy(fieldMask, mask, sizeof mask);
  computeGeo(m);
  portEXIT_CRITICAL(&mux);
}

CRGB rgb(uint16_t c) {
  uint8_t r = (c >> 11) & 0x1f, g = (c >> 5) & 0x3f, b = c & 0x1f;
  return CRGB((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2));
}

// Red, white and blue, one after the other as `pos` goes from 0 to 1 (then
// round again), drifting along and rippling like a flag.
CRGB anthemColor(float pos, uint32_t t) {
  const CRGB C[3] = {CRGB(255, 0, 12), CRGB(200, 200, 200), CRGB(0, 30, 255)};
  float x = pos * 3 - t / 2600.0f;
  x -= 3 * floorf(x / 3);
  int k = min(2, (int)x);
  float f = x - k, edge = f < 0.8f ? 0 : (f - 0.8f) / 0.2f;  // soft edges
  CRGB c = blend(C[k], C[(k + 1) % 3], (uint8_t)(edge * 255));
  return c.nscale8((uint8_t)(180 + 70 * sinf(pos * 19 - t / 330.0f)));
}

// Progress 0..1 through `period` ms (1 if no period).
float progress(uint32_t t, uint16_t period) { return period ? min(1.0f, t / (float)period) : 1; }

void render(const State& s, uint32_t t, bool isBase) {
  const int N = STAND_LEDS;
  CRGB a = rgb(s.a), b = rgb(s.b);
  if (isBase) a.nscale8(BASE_LEVEL), b.nscale8(BASE_LEVEL);
  auto at = [&](int i) -> CRGB& { return scene[s.rev ? N - 1 - i : i]; };

  switch (s.fx) {
    case Fx::Off:
      fill_solid(scene, N, CRGB::Black);
      break;
    case Fx::Solid:
      fill_solid(scene, N, a);
      break;
    case Fx::Split:
      for (int i = 0; i < N; i++) scene[i] = i < N / 2 ? a : b;
      break;
    case Fx::Strobe: {
      uint32_t k = t / 60;
      fill_solid(scene, N, k % 3 == 2 ? CRGB::White : (k % 2 ? b : a));
      break;
    }
    case Fx::Stripes: {
      const int W = 10;
      int off = t / 25;
      for (int i = 0; i < N; i++) at(i) = ((((i - off) % (2 * W)) + 2 * W) % (2 * W) < W) ? a : b;
      break;
    }
    case Fx::Marquee: {
      int phase = t / max<uint16_t>(s.period, 1);
      CRGB dim = a;
      dim.nscale8(28);
      for (int i = 0; i < N; i++) at(i) = (((i - phase) % 3 + 3) % 3 == 0) ? a : dim;
      break;
    }
    case Fx::Wipe: {
      int n = (int)(progress(t, s.period) * N);
      for (int i = 0; i < N; i++) at(i) = i < n ? a : b;
      break;
    }
    case Fx::Curtains: {
      int half = (int)(progress(t, s.period) * (N + 1) / 2);
      for (int i = 0; i < N; i++)
        scene[i] = i < half ? a : (i >= N - half ? b : CRGB::Black);
      break;
    }
    case Fx::Impact: {
      if (t < 60) {
        fill_solid(scene, N, CRGB::White);
      } else if (t < 500) {
        int shake = (500 - t) / 2;
        for (int i = 0; i < N; i++) {
          CRGB c = a;
          c.nscale8(255 - random(shake));
          scene[i] = c;
        }
      } else {
        fill_solid(scene, N, a);
      }
      break;
    }
    case Fx::Blink:
      fill_solid(scene, N, (t / max<uint16_t>(s.period, 1)) % 2 ? b : a);
      break;
    case Fx::Chase: {
      const int BAND = N / 6;
      uint16_t p = max<uint16_t>(s.period, 1);
      int head = (int)((t % p) / (float)p * (N + BAND));
      CRGB dim = a;
      dim.nscale8(70);
      for (int i = 0; i < N; i++) at(i) = (i <= head && i > head - BAND) ? b : dim;
      break;
    }
    case Fx::Comet: {
      const int TAIL = 14;
      int head = (int)(progress(t, s.period) * (N + TAIL));
      for (int i = 0; i < N; i++) {
        int d = head - i;
        if (d >= 0 && d < TAIL) {
          CRGB c = CRGB::White;
          c.nscale8(255 - d * 255 / TAIL);
          at(i) = c | b;
        } else {
          at(i) = b;
        }
      }
      break;
    }
    case Fx::Sparkle: {
      CRGB bg = a;
      bg.nscale8(50);
      for (int i = 0; i < N; i++) {
        scene[i].nscale8(215);
        scene[i] |= bg;
      }
      for (int k = 0; k < N / 25; k++) {
        int r = random(3);
        scene[random(N)] = r == 0 ? a : (r == 1 ? b : CRGB::White);
      }
      break;
    }
    case Fx::Pulse: {
      float p = progress(t, s.period);
      fill_solid(scene, N, blend(a, b, (uint8_t)(p * 255)));
      break;
    }
    case Fx::Towers: {
      int banks = min<int>(12, t / max<uint16_t>(s.period, 1) + 1);
      for (int i = 0; i < N; i++) scene[i] = (i * 12 / N) < banks ? a : CRGB::Black;
      break;
    }
    case Fx::Anthem:
      for (int i = 0; i < N; i++) scene[i] = anthemColor(i / (float)N * 2, t);
      break;
    case Fx::Calendar: {
      // Days to go, one LED each (a whole stand = 180 days). Today's LED, the
      // next to go out, breathes. More than 180: all lit, a slow glint runs.
      int days = s.period, lit = min<int>(days, N);
      CRGB dim = rgb(s.a);
      dim.nscale8(70);
      for (int i = 0; i < N; i++) scene[i] = i < lit ? dim : CRGB::Black;
      if (lit > 0) {
        uint8_t br = 70 + (uint8_t)(185 * (0.5f + 0.5f * sinf(t / 600.0f)));
        CRGB today = rgb(s.a);
        today.nscale8(br);
        if (days > N) {
          int g = (t / 60) % (N + 40);  // glint, with a pause between runs
          if (g < N) scene[g] = today;
        } else {
          scene[lit - 1] = today;
        }
      }
      break;
    }
    case Fx::Fingers: {
      int lit = min<int>(4, t / max<uint16_t>(s.period, 1) + 1);
      CRGB dim = b;
      dim.nscale8(60);
      const int SEG = N / 4, GAP = SEG / 5;
      for (int i = 0; i < N; i++) {
        int f = i / SEG, inSeg = i % SEG;
        bool gap = inSeg < GAP / 2 || inSeg >= SEG - GAP / 2;
        scene[i] = gap ? CRGB::Black : (f < lit ? a : dim);
      }
      break;
    }
  }
}

// ---- field rendering ----
// The task renders from its own copy of the shared state (taken under the
// lock), so the lock is only held for the copy.
bool rMask[FIELD_LEDS];
Geo rGeo;
FieldMap rMap;
FieldSit rSit;
FState rEffect;
bool rFxOn = false, rPreviewOn = false;
YardMap rYards;
bool rYardsOn = false;
FieldMode rMode = FieldMode::Idle;
uint32_t rPreview[FIELD_LEDS];

void snapshotField() {
  memcpy(rMask, fieldMask, sizeof rMask);
  rGeo = geo, rMap = gMap, rSit = sit, rEffect = fEffect;
  rYards = gYards, rYardsOn = gYardsOn;
  rFxOn = fieldFxOn, rPreviewOn = previewOn, rMode = fieldMode;
  if (previewOn) memcpy(rPreview, preview, sizeof rPreview);
}

// LED on sideline A / B for a yard position.
float posA(float y) { return rYardsOn ? interp(rYards.led[0], y) : evenPos(rGeo, 0, y); }
float posB(float y) { return rYardsOn ? interp(rYards.led[1], y) : evenPos(rGeo, 1, y); }
int ledA(float y) { return constrain((int)lroundf(posA(y)), rGeo.a0, rGeo.a1); }
int ledB(float y) { return constrain((int)lroundf(posB(y)), rGeo.b0, rGeo.b1); }

CRGB level(CRGB c, uint8_t l) { return c.nscale8(l); }
const CRGB WHITE_C = CRGB(255, 255, 255);
const CRGB SCRIM_C = CRGB(0, 0, 170);     // line of scrimmage: deep blue
const CRGB YELLOW_C = CRGB(255, 185, 0);  // first down line

void fillWhite(uint8_t l) {
  for (int i = 0; i < FIELD_LEDS; i++) field[i] = rMask[i] ? CRGB(l, l, l) : CRGB::Black;
}
// Both sidelines between two yard positions.
void fillYards(float y0, float y1, CRGB c) {
  if (y0 > y1) std::swap(y0, y1);
  for (int i = ledA(y0); i <= ledA(y1); i++) field[i] = c;
  for (int i = ledB(y1); i <= ledB(y0); i++) field[i] = c;
}
void fillSide(int s, CRGB c) {
  for (int i = max<int>(0, rMap.first[s]); i <= min<int>(FIELD_LEDS - 1, rMap.last[s]); i++) field[i] = c;
}
// One LED on each sideline.
void marker(float y, CRGB c) {
  int a = ledA(y), b = ledB(y);
  field[constrain(a, 0, FIELD_LEDS - 1)] = c;
  field[constrain(b, 0, FIELD_LEDS - 1)] = c;
}

float approach(float cur, float target) {
  if (cur < 0 || target < 0) return target;  // nothing to slide from
  float d = target - cur;
  if (fabsf(d) < 0.3f) return target;
  float stepBy = d * 0.08f;
  if (fabsf(stepBy) < 0.3f) stepBy = d > 0 ? 0.3f : -0.3f;
  return cur + stepBy;
}

void renderGame() {
  fillWhite(FIELD_LEVEL);
  if (!rSit.markers) return;
  curScrim = approach(curScrim, rSit.scrimmage);
  curFirst = rSit.firstDown < 0 ? -1 : approach(curFirst, rSit.firstDown);
  int sa = ledA(curScrim), sb = ledB(curScrim);
  if (curFirst >= 0) {
    // The first down line is placed as a number of LEDs from the scrimmage
    // LED, the same on both sidelines (rounding each sideline separately could
    // leave a 1 LED gap on one side and 2 on the other).
    // Gap in LEDs: the two sidelines' spacing here, averaged.
    float yards = curFirst - curScrim;
    float steps = (fabsf(posA(curFirst) - posA(curScrim)) + fabsf(posB(curFirst) - posB(curScrim))) / 2;
    int gap = (int)lroundf(steps);
    if (gap < 1 && fabsf(yards) > 0.01f) gap = 1;  // never on top of the scrimmage LED
    int dir = yards >= 0 ? 1 : -1;  // sideline A counts up the field, B counts down
    field[constrain(sa + dir * gap, 0, FIELD_LEDS - 1)] = YELLOW_C;
    field[constrain(sb - dir * gap, 0, FIELD_LEDS - 1)] = YELLOW_C;
  }
  field[constrain(sa, 0, FIELD_LEDS - 1)] = SCRIM_C;
  field[constrain(sb, 0, FIELD_LEDS - 1)] = SCRIM_C;
}

// Index of LED i around the field loop, 0..1 (for effects that run round it).
float loopPos(int i) { return (i - rGeo.lo) / (float)max(1, rGeo.hi - rGeo.lo); }

void renderParty(CRGB a, CRGB b, uint32_t t) {
  // Stripes of the two colours racing round the field, with white sparkles.
  const int W = 6;
  int off = t / 20;
  for (int i = 0; i < FIELD_LEDS; i++) {
    if (!rMask[i]) {
      field[i] = CRGB::Black;
      continue;
    }
    field[i] = ((((i - off) % (2 * W)) + 2 * W) % (2 * W) < W) ? a : b;
  }
  for (int k = 0; k < 4; k++) {
    int i = rGeo.lo + random(rGeo.hi - rGeo.lo + 1);
    if (rMask[i]) field[i] = WHITE_C;
  }
}

bool rFinished = false;  // set by an effect that has run its course

void renderFieldFx(const FState& e, uint32_t t) {
  CRGB a = level(rgb(e.a), FIELD_FX_LEVEL), b = level(rgb(e.b), FIELD_FX_LEVEL);
  switch (e.fx) {
    case FieldFx::Touchdown: {
      const uint32_t DRIVE = 1500, ENDZONE = 1100;
      float goal = e.dir > 0 ? 110 : 10, endLine = e.dir > 0 ? 120 : 0;
      if (t < DRIVE + ENDZONE) {
        // The drive: a trail in the team colour follows the ball to the goal line.
        float p = t / (float)DRIVE;
        p = p >= 1 ? 1 : 1 - (1 - p) * (1 - p);  // ease out
        float head = e.from + (goal - e.from) * p;
        fillWhite(FIELD_LEVEL);
        fillYards(e.from, head, a);
        marker(head, WHITE_C);
        if (t >= DRIVE) {  // in! the end zone flashes
          CRGB c = ((t - DRIVE) / 110) % 2 ? WHITE_C : a;
          fillYards(goal, endLine, c);
          fillSide(e.dir > 0 ? rGeo.e120 : rGeo.e0, c);
        }
      } else {
        renderParty(a, b, t);
      }
      break;
    }
    case FieldFx::Party:
      renderParty(a, b, t);
      break;
    case FieldFx::Notice: {
      const uint32_t DRIVE = e.period ? 1500 : 0, PULSES = 2400, FADE = 500;
      CRGB c = level(rgb(e.a), 140);  // softer than a celebration
      float goal = e.dir > 0 ? 110 : 10, endLine = e.dir > 0 ? 120 : 0;
      fillWhite(FIELD_LEVEL);
      if (t >= DRIVE + PULSES + FADE) {
        rFinished = true;
        break;
      }
      float p = DRIVE ? min(1.0f, t / (float)DRIVE) : 1;
      p = 1 - (1 - p) * (1 - p);  // ease out
      if (DRIVE) {
        CRGB trail = c;
        if (t > DRIVE + PULSES) trail.nscale8(255 - 255 * (t - DRIVE - PULSES) / FADE);
        fillYards(e.from, e.from + (goal - e.from) * p, trail);
      }
      if (t >= DRIVE && t < DRIVE + PULSES) {
        // Three slow swells of the team colour in the end zone.
        float ph = (t - DRIVE) / (float)PULSES * 3;
        uint8_t l = (uint8_t)(255 * (0.5f - 0.5f * cosf(ph * 2 * PI)));
        CRGB z = blend(CRGB(FIELD_LEVEL, FIELD_LEVEL, FIELD_LEVEL), c, l);
        fillYards(goal, endLine, z);
        fillSide(e.dir > 0 ? rGeo.e120 : rGeo.e0, z);
      }
      break;
    }
    case FieldFx::Banks: {
      int banks = min<int>(12, t / max<uint16_t>(e.period, 1) + 1);
      for (int i = 0; i < FIELD_LEDS; i++) {
        bool on = rMask[i] && (int)(loopPos(i) * 12) < banks;
        field[i] = on ? CRGB(255, 225, 160).nscale8(FIELD_FX_LEVEL)
                      : (rMask[i] ? CRGB(IDLE_LEVEL, IDLE_LEVEL, IDLE_LEVEL) : CRGB::Black);
      }
      break;
    }
    case FieldFx::Flood: {
      float p = progress(t, e.period);
      fillWhite((uint8_t)(FIELD_FX_LEVEL + (FIELD_LEVEL - FIELD_FX_LEVEL) * p));
      break;
    }
    case FieldFx::RunOut: {
      float p = progress(t, e.period);
      fillWhite(FIELD_LEVEL);
      fillYards(0, 60 * p, a);
      fillYards(120 - 60 * p, 120, b);
      fillSide(rGeo.e0, a);
      fillSide(rGeo.e120, b);
      break;
    }
    case FieldFx::Anthem:
      for (int i = 0; i < FIELD_LEDS; i++)
        field[i] = rMask[i] ? anthemColor(loopPos(i) * 2, t).nscale8(120) : CRGB(CRGB::Black);
      break;
    case FieldFx::Blink: {
      CRGB c = (t / max<uint16_t>(e.period, 1)) % 2 ? b : a;
      for (int i = 0; i < FIELD_LEDS; i++) field[i] = rMask[i] ? c : CRGB::Black;
      break;
    }
  }
}

void renderField(uint32_t now) {
  if (rPreviewOn) {
    for (int i = 0; i < FIELD_LEDS; i++) field[i] = CRGB(rPreview[i]);
  } else if (rFxOn) {
    renderFieldFx(rEffect, now - rEffect.start);
  } else if (rMode == FieldMode::Game) {
    renderGame();
  } else {
    fillWhite(nightLevel >= 0 ? nightLevel : IDLE_LEVEL);
  }
}

void task(void*) {
  for (;;) {
    uint32_t now = millis();
    State s;
    bool isBase;
    portENTER_CRITICAL(&mux);
    isBase = !effectOn;
    s = isBase ? baseState : effect;
    snapshotField();
    portEXIT_CRITICAL(&mux);
    rFinished = false;
    renderField(now);
    if (rFinished) {  // a self-ending field effect is over: back to the game
      portENTER_CRITICAL(&mux);
      if (fieldFxOn && fEffect.start == rEffect.start) fieldFxOn = false;
      portEXIT_CRITICAL(&mux);
    }

    render(s, now - s.start, isBase);
    if (isBase && (s.fx == Fx::Off || (s.fx == Fx::Calendar && nightLevel >= 0))) {
      // No game: a faint white glow, like the field. (Off as an effect, e.g.
      // a dark build-up in an animation, still goes fully dark.)
      uint8_t l = nightLevel >= 0 ? nightLevel : STAND_IDLE_LEVEL;
      fill_solid(stand, STAND_LEDS, CRGB(l, l, l));
    } else {
      for (int i = 0; i < STAND_LEDS; i++) {
        stand[i] = scene[i];
        stand[i].nscale8_video(STAND_LEVEL);
      }
    }
    FastLED.show();
    uint32_t spent = millis() - now;
    vTaskDelay(pdMS_TO_TICKS(spent < FRAME_MS ? FRAME_MS - spent : 1));
  }
}

}  // namespace

void begin() {
  Preferences p;
  p.begin("leds", true);
  gCalibrated = p.getBytes("field", &gMap, sizeof gMap) == sizeof gMap;
  gYardsOn = p.getBytes("yards", &gYards, sizeof gYards) == sizeof gYards;
  p.end();
  if (!gCalibrated) {
    // A guess for ~140 LEDs on a field about 2.2 times as long as it is wide.
    const int16_t f[SIDES] = {0, 22, 70, 92}, l[SIDES] = {22, 70, 92, 139};
    memcpy(gMap.first, f, sizeof f);
    memcpy(gMap.last, l, sizeof l);
  }
  applyMask(gMap, gCalibrated);
  Serial.printf("[leds] field %s: right %d-%d, bottom %d-%d, left %d-%d, top %d-%d\n",
                gCalibrated ? "calibrated" : "not calibrated", gMap.first[RIGHT], gMap.last[RIGHT],
                gMap.first[BOTTOM], gMap.last[BOTTOM], gMap.first[LEFT], gMap.last[LEFT],
                gMap.first[TOP], gMap.last[TOP]);
  FastLED.addLeds<WS2812B, FIELD_PIN, GRB>(field, FIELD_LEDS);
  FastLED.addLeds<WS2812B, STAND_PIN, GRB>(stand, STAND_LEDS);
  FastLED.setMaxPowerInVoltsAndMilliamps(5, MAX_MA);
  // Core 1, alongside the app (Wi-Fi interrupts on core 0 can upset the LED timing).
  xTaskCreatePinnedToCore(task, "leds", 4096, nullptr, 2, nullptr, 1);
}

void base(Fx fx, uint16_t a, uint16_t b, uint16_t period, bool rev) {
  State s;
  s.fx = fx, s.a = a, s.b = b, s.period = period, s.rev = rev, s.start = millis();
  portENTER_CRITICAL(&mux);
  if (!baseState.same(s)) baseState = s;
  portEXIT_CRITICAL(&mux);
}

void play(Fx fx, uint16_t a, uint16_t b, uint16_t period, bool rev) {
  State s;
  s.fx = fx, s.a = a, s.b = b, s.period = period, s.rev = rev, s.start = millis();
  portENTER_CRITICAL(&mux);
  effect = s;
  effectOn = true;
  portEXIT_CRITICAL(&mux);
}

YardMap yardMap() {
  if (gYardsOn) return gYards;
  YardMap m;
  portENTER_CRITICAL(&mux);
  Geo g = geo;
  portEXIT_CRITICAL(&mux);
  for (int s = 0; s < 2; s++)
    for (int k = 0; k < YARD_LINES; k++) m.led[s][k] = (int16_t)lroundf(evenPos(g, s, 10 + 10 * k));
  return m;
}
bool yardsCalibrated() { return gYardsOn; }

void saveYardMap(const YardMap& m) {
  Preferences p;
  p.begin("leds", false);
  p.putBytes("yards", &m, sizeof m);
  p.end();
  portENTER_CRITICAL(&mux);
  gYards = m;
  gYardsOn = true;
  portEXIT_CRITICAL(&mux);
}

Side sidelineSide(int sideline) {
  portENTER_CRITICAL(&mux);
  int s = sideline == 0 ? geo.sideA : geo.sideB;
  portEXIT_CRITICAL(&mux);
  return (Side)s;
}

FieldMap fieldMap() { return gMap; }
bool fieldCalibrated() { return gCalibrated; }

void saveFieldMap(const FieldMap& m) {
  gMap = m;
  gCalibrated = true;
  Preferences p;
  p.begin("leds", false);
  p.putBytes("field", &m, sizeof m);
  p.end();
  applyMask(gMap, true);
}

void fieldPreview(const uint32_t* px) {
  portENTER_CRITICAL(&mux);
  memcpy(preview, px, sizeof preview);
  previewOn = true;
  portEXIT_CRITICAL(&mux);
}

void fieldPreviewEnd() {
  portENTER_CRITICAL(&mux);
  previewOn = false;
  portEXIT_CRITICAL(&mux);
}

void setNight(int level) { nightLevel = level; }

void off() {
  base(Fx::Off);
  portENTER_CRITICAL(&mux);
  fieldMode = FieldMode::Idle;
  haveScrim = haveDrive = false;  // the next game starts fresh
  sit = FieldSit();
  portEXIT_CRITICAL(&mux);
}

void fieldGame(const FieldSit& s) {
  portENTER_CRITICAL(&mux);
  fieldMode = FieldMode::Game;
  sit = s;
  if (s.markers) {
    if (!haveDrive || s.ballDir != lastDir) {  // a new drive starts here
      driveStart = s.scrimmage, driveDir = s.ballDir;
      haveDrive = true;
    }
    lastScrim = s.scrimmage, lastDir = s.ballDir;
    haveScrim = true;
  }
  portEXIT_CRITICAL(&mux);
}

void fieldPlay(FieldFx fx, uint16_t a, uint16_t b, uint16_t period, int8_t dir) {
  FState e;
  e.fx = fx, e.a = a, e.b = b, e.period = period, e.dir = dir, e.start = millis();
  portENTER_CRITICAL(&mux);
  if (fx == FieldFx::Touchdown || fx == FieldFx::Notice) {
    // Replay this team's drive; if the other team had the ball (pick six,
    // return), run from where it changed hands; failing that, from the 25.
    if (haveDrive && driveDir == dir) e.from = driveStart;
    else if (haveScrim) e.from = lastScrim;
    else e.from = dir > 0 ? 35 : 85;
  }
  fEffect = e;
  fieldFxOn = true;
  portEXIT_CRITICAL(&mux);
}

void done() {
  portENTER_CRITICAL(&mux);
  effectOn = false;
  fieldFxOn = false;
  portEXIT_CRITICAL(&mux);
}

}  // namespace leds
