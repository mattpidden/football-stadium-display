#include <algorithm>
#include <new>
#include <vector>

#include "fx.h"
#include "leds.h"
#include "touch.h"
#include "ui.h"
#include "usmap_data.h"

// The trip to the game: a map of the US with a pin for each team's home, the
// flight to where the game is, then a zoom in on that city.
//
// There's no memory for a whole screen, so every frame is drawn in strips: a
// 16-colour picture BAND px high, drawn and sent BANDS times.
namespace fx {
namespace {

using namespace usmap;

constexpr int BAND = 40, BANDS = SCREEN_H / BAND;
constexpr int TITLE_Y = 34;

// The strip's colours.
enum Ink : uint8_t { SEA, LAND, EDGE, AWAY, HOME, WHITE, BLACK, GOLD, MUTED, SPOT, GRID, AWAY_DIM, HOME_DIM };

struct Pt {
  float x, y;
};

struct View {  // the map point in the middle of the screen, and px per map unit
  float x, y, k;
  Pt at(float mx, float my) const { return {SCREEN_W / 2 + (mx - x) * k, SCREEN_H / 2 + 14 + (my - y) * k}; }
  Pt at(const Pt& p) const { return at(p.x, p.y); }
};

float ease(float t) {
  t = constrain(t, 0.0f, 1.0f);
  return t * t * (3 - 2 * t);
}
// 0..1 through a step that starts at `from` and lasts `len` ms.
float step(uint32_t t, uint32_t from, uint32_t len) {
  return t <= from ? 0 : min(1.0f, (t - from) / (float)len);
}

uint16_t dim(uint16_t c, float f) {
  return rgb((uint8_t)(((c >> 11) << 3) * f), (uint8_t)((((c >> 5) & 63) << 2) * f), (uint8_t)(((c & 31) << 3) * f));
}

int findCity(const String& name, const String& state) {
  for (int i = 0; i < CITY_COUNT; i++)
    if (state.equalsIgnoreCase(CITIES[i].state) && name.equalsIgnoreCase(CITIES[i].name)) return i;
  return -1;
}
int findHome(const String& league, const String& id) {
  for (int i = 0; i < HOME_COUNT; i++)
    if (HOMES[i].nfl == (league == "nfl") && HOMES[i].team == id.toInt()) return HOMES[i].city;
  return -1;
}
int findState(const char* code) {
  for (int i = 0; i < STATE_COUNT; i++)
    if (!strcasecmp(STATES[i].code, code)) return i;
  return -1;
}

// Everything a frame needs to know.
struct Trip {
  bool hasAway = false, hasHome = false;
  Pt away, home, venue;
  int awayState = -1, homeState = -1, venueState = -1;
  bool abroad = false;    // not a US game: the flight leaves the map
  bool neutral = false;   // the home team travels too
  String awayAbbr, homeAbbr, title, place, sub;
};

struct Frame {
  View v;
  float awayPin = 0, homePin = 0;  // 0 = not there yet, 1 = landed
  float flight = 0;                // 0..1 along the way
  bool spot = false;               // the venue's state lit up
  float ring = -1;                 // the pulse round the venue, 0..1
  const String* title = nullptr;
  int titleChars = 0;
  bool arrived = false;            // big place name over the map
};

// Fills one state's outline, a scan line at a time.
void fillState(TFT_eSprite& s, const State& st, const View& v, int top, uint8_t ink, std::vector<int16_t>* rows) {
  for (int i = 0; i < BAND; i++) rows[i].clear();
  for (int b = 0; b < st.count; b++) {
    int border = pgm_read_word(&STATE_BORDERS[st.first + b]);
    int from = pgm_read_word(&BORDERS[border]), to = pgm_read_word(&BORDERS[border + 1]);
    Pt a{0, 0};
    for (int i = from; i < to; i++) {
      Pt p = v.at((int16_t)pgm_read_word(&POINTS[i * 2]), (int16_t)pgm_read_word(&POINTS[i * 2 + 1]));
      p.y -= top;
      if (i > from && a.y != p.y) {
        const Pt &hi = a.y < p.y ? a : p, &lo = a.y < p.y ? p : a;
        // Rows whose middle this edge crosses.
        int y0 = max(0, (int)ceilf(hi.y - 0.5f)), y1 = min(BAND - 1, (int)ceilf(lo.y - 0.5f) - 1);
        float slope = (lo.x - hi.x) / (lo.y - hi.y);
        for (int y = y0; y <= y1; y++)
          rows[y].push_back((int16_t)constrain(hi.x + (y + 0.5f - hi.y) * slope, -2000.0f, 2000.0f));
      }
      a = p;
    }
  }
  for (int y = 0; y < BAND; y++) {
    std::sort(rows[y].begin(), rows[y].end());
    for (size_t i = 0; i + 1 < rows[y].size(); i += 2) {
      int x0 = max<int>(0, rows[y][i]), x1 = min<int>(SCREEN_W, rows[y][i + 1]);
      if (x1 > x0) s.drawFastHLine(x0, y, x1 - x0, ink);
    }
  }
}

void drawBorders(TFT_eSprite& s, const View& v, int top) {
  for (int b = 0; b < BORDER_COUNT; b++) {
    int from = pgm_read_word(&BORDERS[b]), to = pgm_read_word(&BORDERS[b + 1]);
    Pt a{0, 0};
    for (int i = from; i < to; i++) {
      Pt p = v.at((int16_t)pgm_read_word(&POINTS[i * 2]), (int16_t)pgm_read_word(&POINTS[i * 2 + 1]));
      p.y -= top;
      bool seen = max(a.y, p.y) >= 0 && min(a.y, p.y) < BAND && max(a.x, p.x) >= 0 && min(a.x, p.x) < SCREEN_W;
      if (i > from && seen) s.drawLine(a.x, a.y, p.x, p.y, EDGE);
      a = p;
    }
  }
}

// A map pin whose point is at p, dropping in from above. The label goes to
// the side with more room (`left`).
void drawPin(TFT_eSprite& s, Pt p, float down, uint8_t ink, const String& label, bool left, int top) {
  if (down <= 0) return;
  // Falls, then a small bounce.
  float h = down < 0.6f ? (1 - (down / 0.6f) * (down / 0.6f)) * 150 : sinf((down - 0.6f) / 0.4f * PI) * 12;
  int x = p.x, y = p.y - top;
  s.fillEllipse(x, y, 7, 3, BLACK);  // shadow
  int cy = y - (int)h - 21;
  if (cy < -40 || cy > BAND + 60) return;
  s.fillTriangle(x - 10, cy + 4, x + 10, cy + 4, x, cy + 22, WHITE);
  s.fillCircle(x, cy, 12, WHITE);
  s.fillTriangle(x - 8, cy + 4, x + 8, cy + 4, x, cy + 18, ink);
  s.fillCircle(x, cy, 10, ink);
  s.fillCircle(x, cy, 4, SEA);
  if (down < 1) return;
  s.setTextFont(4);
  int w = s.textWidth(label) + 12, lx = left ? x - 17 - w : x + 17;
  s.fillRoundRect(lx, cy - 13, w, 26, 6, BLACK);
  s.setTextDatum(MC_DATUM);
  s.setTextColor(WHITE);
  s.drawString(label, lx + w / 2, cy + 2);
  s.setTextFont(1);
}

// Where the flight is at f (0..1): a curve that bulges upwards.
Pt along(const Pt& a, const Pt& b, float f) {
  float lift = min(70.0f, hypotf(b.x - a.x, b.y - a.y) * 0.3f);
  Pt c{(a.x + b.x) / 2, (a.y + b.y) / 2 - lift * 2};
  float g = 1 - f;
  return {g * g * a.x + 2 * g * f * c.x + f * f * b.x, g * g * a.y + 2 * g * f * c.y + f * f * b.y};
}

void drawFlight(TFT_eSprite& s, const Pt& a, const Pt& b, float f, int top) {
  const int N = 26;
  for (int i = 0; i < N * f; i++) {
    Pt p = along(a, b, i / (float)N);
    s.fillCircle(p.x, p.y - top, 2, GOLD);
  }
  if (f <= 0 || f >= 1) return;
  // A football, nose first.
  Pt p = along(a, b, f), q = along(a, b, min(1.0f, f + 0.02f));
  float ang = atan2f(q.y - p.y, q.x - p.x), c = cosf(ang), d = sinf(ang);
  float y = p.y - top;
  if (y < -20 || y > BAND + 20) return;
  for (int i = -11; i <= 11; i++) {
    float r = 6.5f * (1 - (i / 12.0f) * (i / 12.0f));
    s.fillCircle(p.x + c * i, y + d * i, max(1.0f, r), WHITE);
  }
  for (int i = -9; i <= 9; i++) {
    float r = 4.8f * (1 - (i / 10.0f) * (i / 10.0f));
    s.fillCircle(p.x + c * i, y + d * i, max(1.0f, r), SPOT);
  }
  s.drawLine(p.x - c * 4, y - d * 4, p.x + c * 4, y + d * 4, WHITE);
}

void drawFrame(TFT_eSPI& tft, TFT_eSprite& s, const Trip& trip, const Frame& f, std::vector<int16_t>* rows) {
  Pt away = f.v.at(trip.away), home = f.v.at(trip.home), venue = f.v.at(trip.venue);
  for (int b = 0; b < BANDS; b++) {
    const int top = b * BAND;
    s.fillSprite(SEA);
    for (int y = (40 - top % 40) % 40; y < BAND; y += 40) s.drawFastHLine(0, y, SCREEN_W, GRID);
    for (int x = 0; x < SCREEN_W; x += 40) s.drawFastVLine(x, 0, BAND, GRID);
    for (int i = 0; i < STATE_COUNT; i++) {
      const State& st = STATES[i];
      Pt a = f.v.at(st.x0, st.y0), z = f.v.at(st.x1, st.y1);
      if (z.y < top || a.y >= top + BAND || z.x < 0 || a.x >= SCREEN_W) continue;
      uint8_t ink = LAND;
      if (f.spot && i == trip.venueState) ink = HOME;
      else if (!f.spot && f.homePin >= 0.6f && i == trip.homeState) ink = HOME_DIM;
      else if (!f.spot && f.awayPin >= 0.6f && i == trip.awayState) ink = AWAY_DIM;
      fillState(s, st, f.v, top, ink, rows);
    }
    drawBorders(s, f.v, top);

    if (trip.hasAway && f.flight > 0) drawFlight(s, away, venue, f.flight, top);
    if (trip.hasHome && trip.neutral && f.flight > 0) drawFlight(s, home, venue, f.flight, top);
    if (f.ring >= 0) {
      for (int k = 0; k < 2; k++) {
        float r = 6 + 44 * fmodf(f.ring + k * 0.5f, 1);
        s.drawCircle(venue.x, venue.y - top, r, WHITE);
        s.drawCircle(venue.x, venue.y - top, r + 1, WHITE);
      }
    }
    if (!f.arrived) {
      bool awayLeft = trip.hasHome ? away.x < home.x : away.x > SCREEN_W / 2;
      if (away.x < 90) awayLeft = false;
      if (away.x > SCREEN_W - 90) awayLeft = true;
      bool homeLeft = home.x > SCREEN_W - 90 || (home.x >= 90 && trip.hasAway && !awayLeft);
      if (trip.hasAway) drawPin(s, away, f.awayPin, AWAY, trip.awayAbbr, awayLeft, top);
      if (trip.hasHome) drawPin(s, home, f.homePin, HOME, trip.homeAbbr, homeLeft, top);
    } else {
      s.fillCircle(venue.x, venue.y - top, 7, BLACK);
      s.fillCircle(venue.x, venue.y - top, 5, WHITE);
      s.fillCircle(venue.x, venue.y - top, 3, GOLD);
    }

    if (f.title) {
      if (f.arrived) {  // the place's name on a dark band
        const int y0 = 214, h = 102;
        s.fillRect(0, y0 - top, SCREEN_W, h, BLACK);
        s.fillRect(0, y0 - 4 - top, SCREEN_W, 4, HOME);
        s.fillRect(0, y0 + h - top, SCREEN_W, 4, HOME);
      } else {
        s.fillRect(0, 0 - top, SCREEN_W, 58, SEA);
      }
      // Typed out letter by letter.
      int y = (f.arrived ? 252 : TITLE_Y) - top;
      if (y > -50 && y < BAND + 50)
        bigTyped(s, *f.title, f.titleChars, SCREEN_W / 2, y, SCREEN_W - 24, WHITE, 3, f.arrived ? SEA : BLACK, 1);
      if (f.arrived && trip.sub.length()) {
        s.setTextDatum(MC_DATUM);
        s.setTextColor(GOLD);
        s.drawString(trip.sub, SCREEN_W / 2, 294 - top, 4);
      }
    }
    s.pushSprite(0, top);
  }
}

}  // namespace

void roadTrip(TFT_eSPI& tft, const LiveData& d) {
  leds::Scope lights;
  uint16_t awayC, homeC;
  teamPair(d, awayC, homeC);
  awayC = brighten(awayC), homeC = brighten(homeC);

  Trip trip;
  int ac = findHome(d.league, d.away.id), hc = findHome(d.league, d.home.id), vc = findCity(d.city, d.region);
  trip.hasAway = ac >= 0, trip.hasHome = hc >= 0;
  if (ac >= 0) trip.away = {(float)CITIES[ac].x, (float)CITIES[ac].y}, trip.awayState = findState(CITIES[ac].state);
  if (hc >= 0) trip.home = {(float)CITIES[hc].x, (float)CITIES[hc].y}, trip.homeState = findState(CITIES[hc].state);
  trip.venueState = findState(d.region.c_str());
  trip.awayAbbr = d.away.abbr, trip.homeAbbr = d.home.abbr;
  if (vc >= 0) {
    trip.venue = {(float)CITIES[vc].x, (float)CITIES[vc].y};
    // A stadium in the next town along isn't a trip.
    trip.neutral = hc >= 0 && hypotf(trip.venue.x - trip.home.x, trip.venue.y - trip.home.y) > 250;
  } else if (trip.venueState >= 0 && trip.venueState != trip.homeState) {
    const State& st = STATES[trip.venueState];  // a town we don't know: the middle of its state
    trip.venue = {(st.x0 + st.x1) / 2.0f, (st.y0 + st.y1) / 2.0f};
    trip.neutral = true;
  } else if (trip.venueState >= 0 || (d.region.isEmpty() && d.city.isEmpty() && hc >= 0)) {
    trip.venue = trip.home;  // at the home team's
    trip.venueState = trip.homeState;
  } else {
    trip.abroad = trip.neutral = true;  // London, Mexico City...
    bool south = false, west = false;
    for (const char* c : {"Mexico", "Rio", "Paulo", "Melbourne"}) south |= d.city.indexOf(c) >= 0;
    west = d.city.indexOf("Melbourne") >= 0;
    trip.venue = {west ? -2500.0f : south ? 5200.0f : MAP_W + 2500.0f, south ? MAP_H + 1800.0f : 200.0f};
  }
  if (!trip.hasAway && !trip.hasHome && trip.abroad) return;  // nothing to show on a map

  String to = d.city;
  if (trip.venueState >= 0) to += (to.length() ? ", " : "") + String(STATES[trip.venueState].name);
  else if (d.region.length()) to += ", " + d.region;
  to.toUpperCase();
  if (to.isEmpty()) to = "GAME DAY";
  trip.place = to;
  trip.sub = d.away.name + (trip.neutral ? " vs " : " at ") + d.home.name;
  String heading = trip.neutral ? "BOTH TEAMS ARE ON THE ROAD" : "THE " + d.away.name + " HIT THE ROAD";
  heading.toUpperCase();
  if (!trip.hasAway) heading = "THE ROAD TO KICKOFF";

  TFT_eSprite s(&tft);
  s.setColorDepth(4);
  std::vector<int16_t>* rows = new (std::nothrow) std::vector<int16_t>[BAND];
  if (!rows || !s.createSprite(SCREEN_W, BAND)) {  // no memory to spare: go straight in
    delete[] rows;
    return;
  }
  const uint16_t inks[16] = {rgb(10, 20, 38), rgb(44, 58, 82), rgb(92, 110, 140), awayC, homeC, TFT_WHITE,
                             rgb(4, 7, 14), col::gold, col::muted, rgb(140, 78, 36), rgb(16, 29, 52),
                             dim(awayC, 0.6f), dim(homeC, 0.6f)};
  s.createPalette(inks, 16);

  // The whole map, and the venue's state filling the space above the name.
  const float fit = 246.0f / MAP_H;  // between the title and the bottom edge
  const View wide{MAP_W / 2.0f, MAP_H / 2.0f - 14 / fit, fit};
  View close = wide;
  if (!trip.abroad) {
    const State& st = STATES[max(0, trip.venueState)];
    float k = min(330.0f / (st.x1 - st.x0), 180.0f / (st.y1 - st.y0));
    close.k = constrain(k, wide.k * 1.8f, wide.k * 6);
    close.x = ((st.x0 + st.x1) / 2.0f + trip.venue.x) / 2;
    close.y = ((st.y0 + st.y1) / 2.0f + trip.venue.y) / 2 + 66 / close.k;
  }

  const uint32_t AWAY_AT = 900, HOME_AT = 1600, FLY_AT = 2800, FLY = 2400, ZOOM_AT = 5400, ZOOM = 1500;
  const uint32_t NAME_AT = ZOOM_AT + ZOOM, END = trip.abroad ? NAME_AT + 2600 : NAME_AT + 3400;
  int cue = 0;  // which lights have been started
  const uint32_t t0 = millis();
  TouchPoint p;
  for (uint32_t t = 0; t < END && !touchTapped(p); t = millis() - t0) {
    if (cue == 0) leds::play(leds::Fx::Marquee, rgb(120, 150, 210), 0, 160), cue = 1;
    if (cue == 1 && t >= FLY_AT) leds::play(leds::Fx::Comet, 0, dim(awayC, 0.35f), FLY), cue = 2;
    if (cue == 2 && t >= ZOOM_AT) leds::play(leds::Fx::Wipe, homeC, dim(awayC, 0.35f), ZOOM), cue = 3;
    Frame f;
    f.awayPin = step(t, AWAY_AT, 700);
    f.homePin = step(t, HOME_AT, 700);
    f.flight = ease(step(t, FLY_AT, FLY));
    float z = trip.abroad ? 0 : ease(step(t, ZOOM_AT, ZOOM));
    // Zooming by a steady factor looks even; the middle moves in step with it.
    f.v.k = wide.k * powf(close.k / wide.k, z);
    float m = close.k == wide.k ? z : (1 / wide.k - 1 / f.v.k) / (1 / wide.k - 1 / close.k);
    f.v.x = wide.x + (close.x - wide.x) * m;
    f.v.y = wide.y + (close.y - wide.y) * m;
    f.spot = t >= ZOOM_AT;
    f.arrived = t >= NAME_AT;
    if (f.spot && !trip.abroad) f.ring = fmodf((t - ZOOM_AT) / 1400.0f, 1);
    f.title = f.arrived ? &trip.place : t < ZOOM_AT ? &heading : nullptr;
    f.titleChars = (f.arrived ? t - NAME_AT : t) / 38;
    drawFrame(tft, s, trip, f, rows);
  }
  s.deleteSprite();
  delete[] rows;
}

}  // namespace fx
