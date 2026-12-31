#include "fx.h"

#include <new>

#include "fonts/Anton28.h"
#include "fonts/Anton40.h"
#include "fonts/Anton72.h"
#include "leds.h"
#include "logos.h"
#include "touch.h"
#include "ui.h"

namespace fx {
namespace {

const GFXfont* const FONTS[] = {&Anton72, &Anton40, &Anton28};
const uint16_t WHITE = TFT_WHITE, BLACK = TFT_BLACK;

int lum(uint16_t c) {
  int r = (c >> 11) << 3, g = ((c >> 5) & 0x3F) << 2, b = (c & 0x1F) << 3;
  return (r * 299 + g * 587 + b * 114) / 1000;
}

// Blend a towards b by t (0..1).
uint16_t mix(uint16_t a, uint16_t b, float t) {
  auto ch = [&](int shift, int bits) {
    int m = (1 << bits) - 1;
    int x = (a >> shift) & m, y = (b >> shift) & m;
    return ((int)(x + (y - x) * t) & m) << shift;
  };
  return ch(11, 5) | ch(5, 6) | ch(0, 5);
}

}  // namespace

int colorDist(uint16_t a, uint16_t b) {
  int r1 = (a >> 11) << 3, g1 = ((a >> 5) & 0x3F) << 2, b1 = (a & 0x1F) << 3;
  int r2 = (b >> 11) << 3, g2 = ((b >> 5) & 0x3F) << 2, b2 = (b & 0x1F) << 3;
  float rm = (r1 + r2) / 2.0f;
  int dr = r1 - r2, dg = g1 - g2, db = b1 - b2;
  return (int)sqrtf((2 + rm / 256) * dr * dr + 4 * dg * dg + (2 + (255 - rm) / 256) * db * db);
}

bool clashes(uint16_t a, uint16_t b) {
  return colorDist(a, b) < 150 || abs(lum(a) - lum(b)) < 40;
}

uint16_t standOut(uint16_t want, uint16_t bg, std::initializer_list<uint16_t> alts) {
  if (!clashes(want, bg)) return want;
  for (uint16_t c : alts) {
    if (!clashes(c, bg)) return c;
  }
  uint16_t best = textOn(bg);
  for (uint16_t c : alts) {
    if (abs(lum(c) - lum(bg)) > abs(lum(best) - lum(bg))) best = c;
  }
  return best;
}

void teamPair(const LiveData& d, uint16_t& away, uint16_t& home) {
  away = vivid(d.away);
  home = vivid(d.home);
  if (!clashes(away, home)) return;
  // Try the other team colours, then fall back to white for the away side.
  for (uint16_t c : {d.away.alt, d.away.color}) {
    if (c != away && !clashes(c, home) && !clashes(c, col::bg)) { away = c; return; }
  }
  for (uint16_t c : {d.home.alt, d.home.color}) {
    if (c != home && !clashes(c, away) && !clashes(c, col::bg)) { home = c; return; }
  }
  away = clashes(WHITE, home) ? col::muted : WHITE;
}

namespace {
// The home team's colour, bright enough for big words on a dark screen, and the
// same one the kickoff map and cards use.
uint16_t homeWords(const LiveData& d) {
  uint16_t away, home;
  teamPair(d, away, home);
  return brighten(home);
}

// The other team colour, as long as it stands out against `primary`.
uint16_t secondary(const LiveTeam& t, uint16_t primary) {
  uint16_t c = primary == t.color ? t.alt : t.color;
  return clashes(c, primary) ? standOut(WHITE, primary, {BLACK}) : c;
}

// Waits, but returns true early if the screen is tapped (skip).
bool wait(uint32_t ms) {
  uint32_t t0 = millis();
  TouchPoint p;
  while (millis() - t0 < ms) {
    if (touchTapped(p)) return true;
    delay(5);
  }
  return false;
}

void strobe(TFT_eSPI& tft, uint16_t a, uint16_t b, int n) {
  leds::play(leds::Fx::Strobe, a, b);
  for (int i = 0; i < n; i++) {
    tft.fillScreen(i % 3 == 2 ? WHITE : (i % 2 ? b : a));
    delay(60);
  }
}

// Diagonal stripes in the two colours, sliding across the screen.
void stripes(TFT_eSPI& tft, uint16_t a, uint16_t b, int frames) {
  const int W = 56, SLANT = 160;
  leds::play(leds::Fx::Stripes, a, b);
  for (int f = 0; f < frames; f++) {
    int off = (f * 14) % (2 * W);
    int i = 0;
    for (int x0 = -SLANT - 2 * W + off; x0 < SCREEN_W; x0 += W, i++) {
      uint16_t c = (i & 1) ? b : a;
      tft.fillTriangle(x0, 0, x0 + W, 0, x0 + W + SLANT, SCREEN_H, c);
      tft.fillTriangle(x0, 0, x0 + W + SLANT, SCREEN_H, x0 + SLANT, SCREEN_H, c);
    }
  }
}

// One piece of confetti. It remembers the screen pixels it's covering (read
// back from the display) so it can put them back when it moves: the scene
// underneath is never redrawn, so nothing flickers.
struct Piece {
  float x0, y, vy, phase, spin, sway;
  uint8_t w, h;
  uint16_t c;
  bool drawn;
  int16_t dx, dy;
  uint8_t dw, dh;
  uint16_t under[14 * 14];
};

void spawn(Piece& q, const uint16_t* colors, int nColors, bool initial) {
  q.x0 = random(SCREEN_W);
  q.y = initial ? -random(10, SCREEN_H) : -random(10, 60);
  q.vy = random(20, 45) / 10.0f;           // fall speed, px per frame
  q.phase = random(628) / 100.0f;
  q.spin = random(8, 20) / 100.0f;         // how fast it flutters
  q.sway = random(4, 14);                  // side-to-side drift, px
  q.w = random(8, 14);
  q.h = random(5, 9);
  q.c = colors[random(nColors)];
  q.drawn = false;
}

// Falling confetti over whatever is on screen, for `ms` milliseconds.
bool confetti(TFT_eSPI& tft, const uint16_t* colors, int nColors, uint32_t ms) {
  constexpr int N = 44;
  Piece* p = new (std::nothrow) Piece[N];  // ~18 KB, only while animating
  if (!p) return wait(ms);
  for (int i = 0; i < N; i++) spawn(p[i], colors, nColors, true);

  bool skipped = false;
  uint32_t t0 = millis();
  TouchPoint tp;
  while (millis() - t0 < ms && !skipped) {
    // Put back what was under each piece (reverse order, in case they overlap).
    for (int i = N - 1; i >= 0; i--) {
      if (p[i].drawn) tft.pushRect(p[i].dx, p[i].dy, p[i].dw, p[i].dh, p[i].under);
      p[i].drawn = false;
    }
    for (int i = 0; i < N; i++) {
      Piece& q = p[i];
      q.y += q.vy;
      q.phase += q.spin;
      if (q.y > SCREEN_H) spawn(q, colors, nColors, false);
      // Flutter: the piece narrows and widens as it "spins".
      int w = max(2, (int)(q.w * fabsf(cosf(q.phase * 1.7f))));
      int x = (int)(q.x0 + sinf(q.phase) * q.sway) - w / 2;
      int y = (int)q.y;
      // Clip to the screen.
      int x1 = max(x, 0), y1 = max(y, 0);
      int x2 = min(x + w, (int)SCREEN_W), y2 = min(y + (int)q.h, (int)SCREEN_H);
      if (x2 <= x1 || y2 <= y1) continue;
      q.dx = x1, q.dy = y1, q.dw = x2 - x1, q.dh = y2 - y1;
      tft.readRect(q.dx, q.dy, q.dw, q.dh, q.under);
      tft.fillRect(q.dx, q.dy, q.dw, q.dh, q.c);
      q.drawn = true;
    }
    skipped = touchTapped(tp);
    delay(16);
  }
  for (int i = N - 1; i >= 0; i--) {
    if (p[i].drawn) tft.pushRect(p[i].dx, p[i].dy, p[i].dw, p[i].dh, p[i].under);
  }
  delete[] p;
  return skipped;
}

// Team logo on a dark plate (logos are cached blended onto the card colour).
void logoPlate(TFT_eSPI& tft, const LiveTeam& t, int cx, int y) {
  tft.fillRoundRect(cx - 56, y, 112, 112, 14, col::card);
  drawLogo(tft, t.logo, cx - 48, y + 8, 96, t.abbr);
}

String scoreLine(const LiveData& d) {
  return d.away.abbr + " " + d.away.score + "   -   " + d.home.score + " " + d.home.abbr;
}

// The end card of a celebration: logo, big title, score, play description.
// `sub` (optional) is a team line in a pill along the bottom.
void celebrationCard(TFT_eSPI& tft, const LiveTeam& t, uint16_t c1, uint16_t c2,
                     const String& title, const String& line, const String& play,
                     uint32_t confettiMs, const String& sub = "") {
  uint16_t fg = textOn(c1), sh = fg == WHITE ? BLACK : WHITE;
  tft.fillScreen(c1);
  logoPlate(tft, t, SCREEN_W / 2, 10);
  bigText(tft, title, SCREEN_W / 2, 168, SCREEN_W - 20, fg, 3, sh);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(fg);
  tft.drawString(line, SCREEN_W / 2, 226, 4);
  drawWrapped(tft, play, SCREEN_W / 2, 252, SCREEN_W - 40, 2, 18, sub.length() ? 2 : 3, fg, fg);
  if (sub.length()) {
    int w = min(tft.textWidth(sub, 4) + 32, SCREEN_W - 20);
    tft.fillRoundRect(SCREEN_W / 2 - w / 2, 289, w, 28, 14, c2);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(textOn(c2));
    tft.drawString(fitText(tft, sub, w - 20, 4), SCREEN_W / 2, 304, 4);
  }

  // Confetti in the team's colours: the second colour, white, and light /
  // dark shades of both (the primary itself would vanish on the background).
  const uint16_t colors[] = {c2, WHITE, mix(c1, WHITE, 0.55f), mix(c2, WHITE, 0.4f),
                             mix(c1, BLACK, 0.4f), c2};
  leds::play(leds::Fx::Sparkle, c1, c2);
  if (confetti(tft, colors, 6, confettiMs)) return;
  wait(1500);
}

// Ball sails through the uprights.
bool fieldGoalKick(TFT_eSPI& tft, uint16_t bg, uint16_t fg) {
  // Yellow posts, unless that vanishes into the team colour (e.g. Iowa gold).
  const uint16_t POST = standOut(rgb(255, 210, 40), bg, {fg, WHITE, BLACK});
  auto posts = [&]() {
    tft.fillRect(176, 40, 8, 120, POST);   // left upright
    tft.fillRect(296, 40, 8, 120, POST);   // right upright
    tft.fillRect(176, 152, 128, 8, POST);  // crossbar
    tft.fillRect(236, 160, 8, 150, POST);  // base
  };
  tft.fillScreen(bg);
  posts();
  int px = 240, py = 330, pr = 22;
  const uint16_t BALL = rgb(150, 85, 40);
  // A brown ball disappears on dark reds / burnt orange: give it an outline.
  const bool outline = clashes(BALL, bg);
  const uint16_t RIM = standOut(WHITE, bg, {BLACK});
  leds::play(leds::Fx::Comet, 0, mix(bg, BLACK, 0.6f), 900);  // the ball's flight
  for (int f = 0; f <= 24; f++) {
    float t = f / 24.0f;
    int x = 240 + (int)(sin(t * PI) * 50);  // slight hook
    int y = 330 - (int)(t * 270);
    int r = 22 - (int)(t * 16);
    tft.fillEllipse(px, py, pr + 3, pr * 2 / 3 + 3, bg);
    posts();
    if (outline) tft.fillEllipse(x, y, r + 2, r * 2 / 3 + 2, RIM);
    tft.fillEllipse(x, y, r, r * 2 / 3, BALL);
    tft.drawFastHLine(x - r / 2, y, r, WHITE);
    px = x, py = y, pr = r;
    delay(28);
  }
  leds::play(leds::Fx::Blink, fg, WHITE, 180);
  for (int i = 0; i < 3; i++) {
    bigText(tft, "IT'S GOOD!", SCREEN_W / 2, 250, SCREEN_W - 20, i % 2 ? fg : WHITE, 3,
            BLACK, 1);
    if (wait(180)) return true;
  }
  return wait(500);
}

const uint16_t TURF_A = rgb(30, 106, 52), BALL = rgb(150, 85, 40);

// A football that remembers what's under it, so it can move over a busy
// background without redrawing it.
struct MovingBall {
  static constexpr int RX = 13, RY = 8, W = 2 * RX + 2, H = 2 * RY + 2;
  uint16_t under[W * H];
  int x = 0, y = 0;
  bool drawn = false;

  void erase(TFT_eSPI& tft) {
    if (drawn) tft.pushRect(x - RX - 1, y - RY - 1, W, H, under);
    drawn = false;
  }
  void draw(TFT_eSPI& tft, int nx, int ny) {
    x = nx, y = ny;
    tft.readRect(x - RX - 1, y - RY - 1, W, H, under);
    tft.fillEllipse(x, y, RX, RY, BALL);
    tft.drawFastHLine(x - RX / 2, y, RX, WHITE);
    for (int i = -1; i <= 1; i++) tft.drawFastVLine(x + i * RX / 4, y - 2, 5, WHITE);
    drawn = true;
  }
};

// Flash a title 3 times, like "IT'S GOOD!".
bool flashTitle(TFT_eSPI& tft, const String& s, int y, uint16_t c, int largest = 0) {
  leds::play(leds::Fx::Blink, c, WHITE, 170);
  for (int i = 0; i < 4; i++) {
    bigText(tft, s, SCREEN_W / 2, y, SCREEN_W - 20, i % 2 ? c : WHITE, 3, BLACK, largest);
    if (wait(170)) return true;
  }
  return false;
}

// Side-on pass in the air; it's picked off at the top of its flight.
bool interceptArc(TFT_eSPI& tft, uint16_t c1, const String& title) {
  tft.fillScreen(col::bg);
  tft.fillRect(0, 290, SCREEN_W, 30, TURF_A);
  tft.fillRect(0, 290, SCREEN_W, 2, WHITE);

  leds::play(leds::Fx::Comet, 0, 0, 800);  // the pass in the air
  MovingBall* ball = new (std::nothrow) MovingBall;
  if (!ball) return wait(800);
  const float CATCH = 0.62f;
  const int N = 22;
  for (int f = 0; f <= N; f++) {
    float t = CATCH * f / N;
    int x = 30 + (int)(420 * t);
    int y = 272 - (int)(220 * 4 * t * (1 - t));
    ball->erase(tft);
    ball->draw(tft, x, y);
    delay(30);
  }
  int cx = ball->x, cy = ball->y;
  delete ball;

  // Snatched: rings burst out from the catch.
  leds::play(leds::Fx::Impact, c1);
  for (int r = 18; r <= 100; r += 12) {
    uint16_t c = (r / 12) % 2 ? c1 : WHITE;
    tft.drawCircle(cx, cy, r, c);
    tft.drawCircle(cx, cy, r + 1, c);
    tft.drawCircle(cx, cy, r + 2, c);
    delay(30);
  }
  tft.fillCircle(cx, cy, 16, c1);
  tft.fillEllipse(cx, cy, MovingBall::RX, MovingBall::RY, BALL);
  tft.drawFastHLine(cx - MovingBall::RX / 2, cy, MovingBall::RX, WHITE);
  if (flashTitle(tft, title, 230, c1)) return true;
  return wait(600);
}

// The (retired, much missed) Miami turnover chain: a gold chain is draped
// link by link, then the "U" pendant drops.
bool turnoverChain(TFT_eSPI& tft, uint16_t c1, uint16_t c2) {
  uint16_t bg = lum(c2) < 110 ? c2 : mix(c1, BLACK, 0.6f);
  const uint16_t GOLD = standOut(rgb(240, 190, 40), bg, {WHITE}), DARK = mix(GOLD, BLACK, 0.45f);
  const uint16_t SHINE = mix(GOLD, WHITE, 0.6f);
  tft.fillScreen(bg);

  // Links spaced evenly along a U-shaped curve.
  const int CX = 240, R = 200, TOP = -10, BOTTOM = 122;
  int lx[64], ly[64], n = 0;
  float acc = 0, px = CX - R, py = TOP;
  lx[n] = (int)px, ly[n] = (int)py, n++;
  for (int x = CX - R + 1; x <= CX + R && n < 64; x++) {
    float u = (x - CX) / (float)R;
    float y = TOP + (BOTTOM - TOP) * (1 - u * u);
    acc += sqrtf(1 + (y - py) * (y - py));
    px = x, py = y;
    if (acc >= 13) {
      lx[n] = x, ly[n] = (int)y, n++;
      acc = 0;
    }
  }
  auto link = [&](int i) {
    int x = lx[i], y = ly[i];
    if (i % 2 == 0) {  // ring, face-on
      tft.fillEllipse(x + 1, y + 1, 8, 6, DARK);
      tft.fillEllipse(x, y, 8, 6, GOLD);
      tft.fillEllipse(x, y, 4, 2, bg);
      tft.drawPixel(x - 4, y - 3, SHINE);
      tft.drawPixel(x - 3, y - 4, SHINE);
    } else {  // ring, side-on
      tft.fillRoundRect(x - 7, y - 2, 14, 5, 2, DARK);
      tft.fillRoundRect(x - 7, y - 3, 14, 4, 2, GOLD);
      tft.drawFastHLine(x - 4, y - 2, 6, SHINE);
    }
  };
  leds::play(leds::Fx::Curtains, GOLD, GOLD, 900);  // draped from both ends
  for (int i = 0; i < (n + 1) / 2; i++) {
    link(i);
    link(n - 1 - i);
    if (wait(16)) return true;
  }
  // Pendant.
  const int PY = 172;
  leds::play(leds::Fx::Impact, GOLD);
  tft.fillRect(CX - 2, BOTTOM + 4, 5, 10, GOLD);
  tft.fillCircle(CX + 3, PY + 3, 44, DARK);
  tft.fillCircle(CX, PY, 44, GOLD);
  tft.fillCircle(CX, PY, 37, rgb(250, 238, 200));  // CREAM
  const uint16_t CREAM = rgb(250, 238, 200);
  uint16_t letter = standOut(c1, CREAM, {c2, BLACK});
  bigText(tft, "U", CX, PY - 2, 70, letter, 3, standOut(c2, CREAM, {BLACK}));
  for (int a = 0; a < 3; a++) tft.drawLine(CX - 30 + a, PY - 24, CX - 18 + a, PY - 36, WHITE);
  if (wait(400)) return true;
  leds::play(leds::Fx::Sparkle, GOLD, c1);
  bigText(tft, "TURNOVER!", SCREEN_W / 2, 252, SCREEN_W - 20, WHITE, 3, BLACK, 1);
  drawCentered(tft, "BRING OUT THE CHAIN!", 294, 4, standOut(col::gold, bg, {WHITE}), bg);
  return wait(2200);
}

// C - A - N - E - S: letters slam in one at a time, then the finale.
bool spellOut(TFT_eSPI& tft, const char* letters, const char* finale, uint16_t c1, uint16_t c2) {
  uint16_t bg = lum(c2) < 110 ? c2 : mix(c1, BLACK, 0.55f);
  tft.fillScreen(bg);
  int n = strlen(letters);
  int colW = (SCREEN_W - 40) / max(n, 1);
  for (int i = 0; i < n; i++) {
    int x0 = 20 + colW * i;
    leds::play(leds::Fx::Pulse, WHITE, c1, 300);
    tft.fillRect(x0 + 4, 60, colW - 8, 140, WHITE);
    delay(45);
    tft.fillRect(x0 + 4, 60, colW - 8, 140, bg);
    bigText(tft, String(letters[i]), x0 + colW / 2, 128, colW, WHITE, 4, standOut(c1, bg, {BLACK}));
    if (wait(300)) return true;
  }
  if (flashTitle(tft, finale, 248, standOut(c1, bg, {WHITE}))) return true;
  return wait(900);
}

// Whose house? COOGS' HOUSE! (three times, like the stadium does it).
bool callResponse(TFT_eSPI& tft, const char* call, const char* resp, uint16_t c1, uint16_t c2) {
  for (int i = 0; i < 3; i++) {
    uint16_t bg = i % 2 ? c2 : c1;
    uint16_t fg = i % 2 ? c1 : textOn(c1);
    leds::play(leds::Fx::Solid, bg);
    tft.fillScreen(bg);
    bigText(tft, call, SCREEN_W / 2, 96, SCREEN_W - 40, fg, 3, BLACK, 1);
    if (wait(520)) return true;
    leds::play(leds::Fx::Impact, bg);
    bigText(tft, resp, SCREEN_W / 2, 200, SCREEN_W - 20, fg, 4, BLACK);
    if (wait(720)) return true;
  }
  return false;
}

// "BATTLE RED!": the shout flashing on the team colour.
bool shout(TFT_eSPI& tft, const char* text, uint16_t c1, uint16_t c2) {
  leds::play(leds::Fx::Blink, c1, WHITE, 170);
  tft.fillScreen(c1);
  if (flashTitle(tft, text, SCREEN_H / 2, standOut(c2, c1, {WHITE, BLACK}))) return true;
  return wait(900);
}

// The Cougar paw: a raised hand with the ring finger held down by the thumb.
bool pawsUp(TFT_eSPI& tft, const LiveTeam& t) {
  uint16_t c1 = vivid(t), c2 = secondary(t, c1);
  uint16_t bg = lum(c2) < 110 ? c2 : mix(c1, BLACK, 0.55f);
  const uint16_t SKIN = WHITE, LINE = rgb(190, 190, 190);
  const uint16_t shadow = standOut(c1, bg, {BLACK});
  leds::play(leds::Fx::Pulse, WHITE, c1, 500);
  tft.fillScreen(bg);
  const int PX = 54, PY = 176, PW = 136, PH = 118, FW = 28, GAP = 8;
  const int heights[4] = {104, 124, 0, 86};  // index, middle, ring (down), pinky
  auto palm = [&](bool withShadow) {
    if (withShadow) tft.fillRoundRect(PX + 7, PY + 7, PW, PH, 22, shadow);
    tft.fillRoundRect(PX, PY, PW, PH, 22, SKIN);
  };
  palm(true);
  for (int f = 0; f < 4; f++) {
    int fx0 = PX + f * (FW + GAP);
    if (heights[f] == 0) {  // the ring finger, folded down: just a knuckle
      tft.fillRoundRect(fx0, PY - 10, FW, 34, FW / 2, SKIN);
      continue;
    }
    for (int s = 1; s <= 6; s++) {
      int hh = heights[f] * s / 6 + 24;
      tft.fillRoundRect(fx0 + 7, PY + 24 - hh + 7, FW, hh, FW / 2, shadow);
      tft.fillRoundRect(fx0, PY + 24 - hh, FW, hh, FW / 2, SKIN);
      palm(false);
      delay(16);
    }
  }
  // The thumb comes across and holds the ring finger down.
  int ringX = PX + 2 * (FW + GAP);
  for (int w = 20; w <= ringX + FW - PX - 6; w += 12) {
    tft.fillRoundRect(PX + 6, PY + 18, w, 30, 15, LINE);
    tft.fillRoundRect(PX + 6, PY + 16, w - 2, 28, 14, SKIN);
    delay(20);
  }
  if (wait(200)) return true;
  leds::play(leds::Fx::Blink, c1, WHITE, 200);
  bigText(tft, "PAWS", 340, 110, 250, WHITE, 3, BLACK, 0);
  if (wait(250)) return true;
  bigText(tft, "UP!", 340, 196, 250, standOut(c1, bg, {WHITE}), 4, BLACK, 0);
  if (wait(250)) return true;
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(WHITE, bg);
  tft.drawString("GO COOGS!", 340, 262, 4);
  leds::play(leds::Fx::Solid, c1);
  return wait(2000);
}

// One bull's head, horns up, for the parade.
void bull(TFT_eSPI& tft, int x, int y, uint16_t head, uint16_t horn, uint16_t snout) {
  for (int side : {-1, 1}) {  // horns: a curve of shrinking dots
    for (int i = 0; i <= 10; i++) {
      float t = i / 10.0f;
      int hx = x + side * (12 + (int)(20 * t));
      int hy = y - 6 - (int)(22 * t * t);
      tft.fillCircle(hx, hy, 6 - (int)(4 * t), horn);
    }
  }
  tft.fillRoundRect(x - 16, y - 12, 32, 30, 10, head);
  tft.fillRoundRect(x - 11, y + 8, 22, 14, 7, snout);
  tft.fillCircle(x - 5, y + 15, 2, head);
  tft.fillCircle(x + 5, y + 15, 2, head);
  tft.fillCircle(x - 7, y - 2, 3, WHITE);
  tft.fillCircle(x + 7, y - 2, 3, WHITE);
}

// "BULLS ON PARADE!": a herd of bulls marches across the screen.
bool bullsParade(TFT_eSPI& tft, const LiveTeam& t) {
  uint16_t red = vivid(t);  // Texans: Battle Red (the navy primary is too dark)
  uint16_t bg = lum(t.color) < 60 ? t.color : mix(red, BLACK, 0.7f);
  uint16_t head = standOut(red, bg, {WHITE});
  leds::play(leds::Fx::Chase, red, WHITE, 700);
  tft.fillScreen(bg);
  // The title stamps in.
  tft.fillRect(0, 34, SCREEN_W, 80, WHITE);
  delay(45);
  tft.fillRect(0, 34, SCREEN_W, 80, bg);
  bigText(tft, "BULLS ON PARADE!", SCREEN_W / 2, 74, SCREEN_W - 20, WHITE, 4, red);
  // The parade: five bulls, bobbing as they march, left to right.
  const int BAND_Y = 150, BAND_H = 110, N = 5, SPACING = 96;
  for (int f = 0; f <= 44; f++) {
    tft.fillRect(0, BAND_Y, SCREEN_W, BAND_H, bg);
    int lead = -60 + f * 14;
    for (int k = 0; k < N; k++) {
      int x = lead - k * SPACING;
      if (x < -50 || x > SCREEN_W + 50) continue;
      int y = BAND_Y + 58 + (int)(6 * sinf((f + k * 2) * 0.9f));
      bull(tft, x, y, head, WHITE, rgb(230, 200, 200));
    }
    if (wait(28)) return true;
  }
  String who = t.name + " DEFENSE";
  who.toUpperCase();
  drawCentered(tft, who, 292, 4, WHITE, bg);
  leds::play(leds::Fx::Stripes, red, WHITE);
  return wait(1600);
}

// A solid arrowhead pointing left or right.
void arrow(TFT_eSPI& tft, int x, int y, bool right, uint16_t c) {
  int d = right ? 1 : -1;
  tft.fillTriangle(x - 9 * d, y - 12, x + 9 * d, y, x - 9 * d, y + 12, c);
}

}  // namespace

uint16_t vivid(uint16_t primary, uint16_t alt) {
  if (lum(primary) >= 45) return primary;
  if (lum(alt) >= 45) return alt;
  return col::accent;
}

uint16_t brighten(uint16_t c) {
  int r = (c >> 11) << 3, g = ((c >> 5) & 0x3F) << 2, b = (c & 0x1F) << 3;
  int top = max(r, max(g, b));
  if (top == 0 || top >= 150) return c;
  return rgb(r * 150 / top, g * 150 / top, b * 150 / top);
}

uint16_t vivid(const LiveTeam& t) { return vivid(t.color, t.alt); }

uint16_t textOn(uint16_t bg) { return lum(bg) > 150 ? BLACK : WHITE; }

void bigText(TFT_eSPI& tft, const String& s, int x, int y, int maxW, uint16_t fg, int shadow,
             uint16_t shadowColor, int largest) {
  const GFXfont* f = FONTS[2];
  for (int i = largest; i < 3; i++) {
    tft.setFreeFont(FONTS[i]);
    if (tft.textWidth(s) <= maxW) {
      f = FONTS[i];
      break;
    }
  }
  tft.setFreeFont(f);
  String text = s;
  if (tft.textWidth(text) > maxW) {  // too long even at the smallest size
    while (text.length() > 1 && tft.textWidth(text + "..") > maxW) text.remove(text.length() - 1);
    text.trim();
    text += "..";
  }
  tft.setTextDatum(MC_DATUM);
  if (shadow) {
    tft.setTextColor(shadowColor);
    tft.drawString(text, x + shadow, y + shadow);
  }
  tft.setTextColor(fg);
  tft.drawString(text, x, y);
  tft.setTextFont(1);  // back to numbered fonts (clears the free font)
}

void bigTyped(TFT_eSPI& tft, const String& s, int chars, int x, int y, int maxW, uint16_t fg,
              int shadow, uint16_t shadowColor, int largest) {
  int size = largest;
  tft.setFreeFont(FONTS[size]);
  while (size < 2 && tft.textWidth(s) > maxW) tft.setFreeFont(FONTS[++size]);
  if (chars >= (int)s.length() || tft.textWidth(s) > maxW) {
    bigText(tft, s, x, y, maxW, fg, shadow, shadowColor, size);
    return;
  }
  String part = s.substring(0, chars);
  int cx = x - (tft.textWidth(s) - tft.textWidth(part)) / 2;
  bigText(tft, part, cx, y, maxW, fg, shadow, shadowColor, size);
}

bool bigTextFits(TFT_eSPI& tft, const String& s, int maxW) {
  tft.setFreeFont(FONTS[2]);
  bool ok = tft.textWidth(s) <= maxW;
  tft.setTextFont(1);
  return ok;
}

void score(TFT_eSPI& tft, ScoreKind kind, const LiveData& d, bool homeScored,
           const teams::Lore* lore) {
  leds::Scope lights;  // stand LEDs back to normal when this ends
  const LiveTeam& t = homeScored ? d.home : d.away;
  uint16_t c1 = vivid(t), c2 = secondary(t, c1);
  if (kind == ScoreKind::ExtraPoint) {
    banner(tft, t.abbr + " EXTRA POINT GOOD", c1);
    return;
  }

  const char* title = "SCORE!";
  bool td = false;
  switch (kind) {
    case ScoreKind::Touchdown: title = "TOUCHDOWN!"; td = true; break;
    case ScoreKind::PickSix: title = "PICK SIX!"; td = true; break;
    case ScoreKind::ScoopAndScore: title = "SCOOP & SCORE!"; td = true; break;
    case ScoreKind::ReturnTouchdown: title = "RETURN TOUCHDOWN!"; td = true; break;
    case ScoreKind::FieldGoal: title = "FIELD GOAL!"; break;
    case ScoreKind::TwoPoint: title = "2-POINT CONVERSION!"; break;
    case ScoreKind::Safety: title = "SAFETY!"; break;
    default: break;
  }

  if (kind == ScoreKind::FieldGoal) {
    if (fieldGoalKick(tft, c1, c2)) return;
  } else if (td) {
    // Field LEDs: the scoring drive (or the return) runs into the end zone.
    // The away team attacks the yard-120 end.
    leds::fieldPlay(leds::FieldFx::Touchdown, c1, c2, 0, homeScored ? -1 : 1);
    if (kind == ScoreKind::PickSix && interceptArc(tft, c1, "PICKED OFF!")) return;
    strobe(tft, c1, c2, 9);
    stripes(tft, c1, c2, 18);
    if (lore && lore->tdChant == teams::TdChant::SpellOut &&
        spellOut(tft, lore->chantA, lore->chantB, c1, c2))
      return;
    if (lore && lore->tdChant == teams::TdChant::CallResponse &&
        callResponse(tft, lore->chantA, lore->chantB, c1, c2))
      return;
    if (lore && lore->tdChant == teams::TdChant::Shout && shout(tft, lore->chantA, c1, c2)) return;
  } else {
    strobe(tft, c1, c2, 5);
    stripes(tft, c1, c2, 10);
  }
  String sub;
  if (lore && lore->pushUps && lore->mascot) sub = String(lore->mascot) + ": " + t.score + " push-ups!";
  celebrationCard(tft, t, c1, c2, title, scoreLine(d), d.lastPlayText, td ? 4500 : 2500, sub);
}

void banner(TFT_eSPI& tft, const String& text, uint16_t color, bool shake) {
  leds::Scope lights;  // stand LEDs back to normal when this ends
  const int y0 = 112, h = 96;
  uint16_t fg = textOn(color), sh = fg == WHITE ? BLACK : WHITE;
  leds::play(leds::Fx::Wipe, color, 0, 120);
  for (int i = 1; i <= 10; i++) {
    tft.fillRect(0, y0, SCREEN_W * i / 10, h, color);
    delay(12);
  }
  tft.fillRect(0, y0 - 5, SCREEN_W, 5, WHITE);
  tft.fillRect(0, y0 + h, SCREEN_W, 5, WHITE);
  if (shake) {
    // Impact: white flash, then the text shudders and settles.
    leds::play(leds::Fx::Impact, color);
    tft.fillRect(0, y0, SCREEN_W, h, WHITE);
    delay(50);
    const int offs[] = {-14, 12, -9, 7, -4, 2};
    for (int dx : offs) {
      tft.fillRect(0, y0, SCREEN_W, h, color);
      bigText(tft, text, SCREEN_W / 2 + dx, y0 + h / 2 + dx / 3, SCREEN_W - 40, fg, 3, sh);
      delay(45);
    }
    tft.fillRect(0, y0, SCREEN_W, h, color);
  }
  bigText(tft, text, SCREEN_W / 2, y0 + h / 2, SCREEN_W - 24, fg, 3, sh);
  wait(2400);
}

void takeaway(TFT_eSPI& tft, const LiveData& d, bool home, bool interception,
              const teams::Lore* lore) {
  leds::Scope lights;  // stand LEDs back to normal when this ends
  const LiveTeam& t = home ? d.home : d.away;
  uint16_t c1 = vivid(t), c2 = secondary(t, c1);
  bool chain = lore && lore->turnoverChain;
  if (interception) {
    if (interceptArc(tft, c1, chain ? "PICKED OFF!" : "INTERCEPTION!")) return;
  } else if (!chain) {
    banner(tft, "FUMBLE RECOVERED!", c1, true);
  }
  if (chain && turnoverChain(tft, c1, c2)) return;
  defensiveStop(tft, t, lore);
}

void defensiveStop(TFT_eSPI& tft, const LiveTeam& t, const teams::Lore* lore, bool sack) {
  if (!lore) return;
  leds::Scope lights;
  if (lore->pawSign && !sack) pawsUp(tft, t);
  else if (lore->bullsOnParade) bullsParade(tft, t);
}

void turnoverOnDowns(TFT_eSPI& tft, const LiveData& d, bool defenceHome) {
  leds::Scope lights;  // stand LEDs back to normal when this ends
  const LiveTeam& t = defenceHome ? d.home : d.away;
  uint16_t c1 = vivid(t);
  const uint16_t LINE = rgb(255, 214, 0);
  const int Y0 = 100, Y1 = 180, BY = 140, LX = 330;  // turf band, ball, line to gain
  tft.fillScreen(col::bg);
  tft.fillRect(0, Y0, SCREEN_W, Y1 - Y0, TURF_A);
  tft.fillRect(0, Y0, SCREEN_W, 2, WHITE);
  tft.fillRect(0, Y1 - 2, SCREEN_W, 2, WHITE);
  tft.fillRect(LX - 3, Y0 - 34, 7, Y1 - Y0 + 68, LINE);
  tft.setTextDatum(BC_DATUM);
  tft.setTextColor(LINE);
  tft.drawString("4TH DOWN", LX, Y0 - 40, 4);

  // The ball slides in, slowing down... and stops just short.
  leds::play(leds::Fx::Wipe, c1, 0, 1100);  // the ball's march up to the line
  MovingBall* ball = new (std::nothrow) MovingBall;
  if (!ball) return;
  const int N = 30, X0 = 20, X1 = LX - MovingBall::RX - 24;  // a yard short
  for (int f = 0; f <= N; f++) {
    float p = 1 - powf(1 - f / (float)N, 3);  // ease out
    ball->erase(tft);
    ball->draw(tft, X0 + (int)((X1 - X0) * p), BY);
    delay(f < N - 8 ? 22 : 45);
  }
  delete ball;
  if (wait(450)) return;

  // How short: a little gap marker between the ball and the line.
  tft.fillRect(X1 + MovingBall::RX + 2, BY - 1, LX - 3 - (X1 + MovingBall::RX + 2), 3, col::live);
  leds::play(leds::Fx::Blink, c1, WHITE, 150);
  for (int i = 0; i < 4; i++) {
    bigText(tft, "SHORT!", SCREEN_W / 2, 242, SCREEN_W - 20, i % 2 ? c1 : WHITE, 3, BLACK);
    if (wait(150)) return;
  }
  leds::play(leds::Fx::Solid, c1);
  tft.fillRect(0, 196, SCREEN_W, SCREEN_H - 196, c1);
  tft.fillRect(0, 196, SCREEN_W, 4, WHITE);
  uint16_t fg = textOn(c1);
  bigText(tft, "SHORT!", SCREEN_W / 2, 240, SCREEN_W - 20, fg, 4, fg == WHITE ? BLACK : WHITE);
  drawCentered(tft, t.abbr + " BALL  -  TURNOVER ON DOWNS", 298, 4, fg, c1);
  wait(2200);
}

void firstDown(TFT_eSPI& tft, const LiveData& d, bool home, const teams::Lore& lore) {
  leds::Scope lights;  // stand LEDs back to normal when this ends
  const LiveTeam& t = home ? d.home : d.away;
  uint16_t c1 = vivid(t), fg = textOn(c1), sh = fg == WHITE ? BLACK : WHITE;
  bool right = !home;  // on our field drawing the away team attacks the right end zone
  const int y0 = 82, h = 156;
  leds::play(leds::Fx::Wipe, c1, 0, 120, !right);
  for (int i = 1; i <= 10; i++) {
    int w = SCREEN_W * i / 10;
    tft.fillRect(right ? 0 : SCREEN_W - w, y0, w, h, c1);
    delay(12);
  }
  tft.fillRect(0, y0 - 5, SCREEN_W, 5, WHITE);
  tft.fillRect(0, y0 + h, SCREEN_W, 5, WHITE);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(fg);
  tft.drawString("AND THAT'S GOOD FOR ANOTHER", SCREEN_W / 2, y0 + 24, 4);
  bigText(tft, String(lore.name) + " FIRST DOWN!", SCREEN_W / 2, y0 + 72, SCREEN_W - 24, fg, 3,
          sh, 1);

  // Everybody points: a row of arrows with a wave running the offence's way.
  const int N = 11, AY = y0 + 128;
  uint16_t dim = mix(c1, BLACK, 0.35f);
  uint16_t lit = standOut(WHITE, c1, {fg});
  leds::play(leds::Fx::Chase, c1, lit, (N + 3) * 45, !right);  // the wave, same way
  for (int step = 0; step < 3 * (N + 3); step++) {
    int head = step % (N + 3);
    for (int k = 0; k < N; k++) {
      int pos = right ? k : N - 1 - k;  // position along the direction of travel
      bool on = pos <= head && pos > head - 3;
      arrow(tft, 40 + k * 40, AY, right, on ? lit : dim);
    }
    if (wait(45)) return;
  }
  wait(500);
}

void darkSide(TFT_eSPI& tft, const LiveTeam& opponent) {
  leds::Scope lights;  // stand LEDs back to normal when this ends
  const uint16_t RED = rgb(235, 20, 20), DIM = rgb(110, 0, 0), GREY = rgb(170, 170, 170);
  leds::play(leds::Fx::Off);
  tft.fillScreen(BLACK);
  drawCentered(tft, opponent.abbr, 50, 4, GREY, BLACK);
  // The march: three even beats, then two triplets.
  const char* beats[] = {"DUN", "DUN", "DUN", "DUN-DA-DUN", "DUN-DA-DUN"};
  const int gaps[] = {480, 480, 480, 560, 900};
  String row1 = "DUN   DUN   DUN", row2 = "DUN-DA-DUN    DUN-DA-DUN";
  int r1x = SCREEN_W / 2 - tft.textWidth(row1, 4) / 2;
  int r2x = SCREEN_W / 2 - tft.textWidth(row2, 4) / 2;
  String shown1, shown2;
  for (int i = 0; i < 5; i++) {
    bigText(tft, "3RD DOWN", SCREEN_W / 2, 134, SCREEN_W - 20, RED, 3, DIM, 0);
    tft.setTextDatum(ML_DATUM);
    tft.setTextColor(GREY, BLACK);
    if (i < 3) {
      shown1 += (i ? "   " : "") + String(beats[i]);
      tft.drawString(shown1, r1x, 226, 4);
    } else {
      shown2 += (i > 3 ? "    " : "") + String(beats[i]);
      tft.drawString(shown2, r2x, 264, 4);
    }
    leds::play(leds::Fx::Pulse, RED, DIM, gaps[i]);  // a red throb on every beat
    delay(110);
    bigText(tft, "3RD DOWN", SCREEN_W / 2, 134, SCREEN_W - 20, DIM, 3, BLACK, 0);
    if (wait(gaps[i])) return;
  }
}

void fourthQuarter(TFT_eSPI& tft, const LiveTeam& t, const char* lines) {
  leds::Scope lights;  // stand LEDs back to normal when this ends
  uint16_t c1 = vivid(t), c2 = secondary(t, c1);
  uint16_t bg = lum(c2) < 110 ? c2 : mix(c1, BLACK, 0.55f);
  const uint16_t SKIN = WHITE, LINE = rgb(190, 190, 190);
  const uint16_t shadow = standOut(c1, bg, {BLACK});  // the hand's 3D edge
  const uint16_t big = standOut(c1, bg, {WHITE});     // the "4TH"
  tft.fillScreen(bg);

  // A raised hand, four fingers up and the thumb tucked across the palm.
  const int PX = 54, PY = 176, PW = 136, PH = 118, FW = 28, GAP = 8;
  const int heights[4] = {100, 122, 112, 84};
  auto palm = [&](bool withShadow) {
    if (withShadow) tft.fillRoundRect(PX + 7, PY + 7, PW, PH, 22, shadow);
    tft.fillRoundRect(PX, PY, PW, PH, 22, SKIN);
    tft.fillRoundRect(PX + 18, PY + 44, PW - 30, 28, 14, LINE);  // thumb
    tft.fillRoundRect(PX + 18, PY + 42, PW - 32, 26, 13, SKIN);
  };
  palm(true);
  leds::play(leds::Fx::Fingers, c1, c1, 228);  // a finger goes up every 228 ms
  for (int f = 0; f < 4; f++) {
    int fx0 = PX + f * (FW + GAP);
    for (int s = 1; s <= 6; s++) {
      int hh = heights[f] * s / 6 + 24;
      tft.fillRoundRect(fx0 + 7, PY + 24 - hh + 7, FW, hh, FW / 2, shadow);
      tft.fillRoundRect(fx0, PY + 24 - hh, FW, hh, FW / 2, SKIN);
      palm(false);
      delay(18);
    }
    if (wait(120)) return;
  }

  // Text, one line at a time, the middle one biggest: "THIS IS OUR / 4TH / QUARTER".
  String parts[3];
  int n = 0;
  String all = lines;
  while (n < 3 && all.length()) {
    int bar = all.indexOf('|');
    parts[n++] = bar < 0 ? all : all.substring(0, bar);
    all = bar < 0 ? "" : all.substring(bar + 1);
  }
  const int TX = 340, ys[3] = {84, 164, 246};
  for (int i = 0; i < n; i++) {
    bool mid = n == 3 && i == 1;
    bigText(tft, parts[i], TX, ys[i], 250, mid ? big : WHITE, mid ? 4 : 3, BLACK, mid ? 0 : 1);
    if (wait(260)) return;
  }
  wait(2600);
}

namespace {

// Both logos and names with VS between, sliding in from the sides in `frames`
// steps (1 = just there). Leaves the bottom of the screen free.
void teamsFacing(TFT_eSPI& tft, const LiveData& d, int frames) {
  const int LY = 40, AX = 70, HX = SCREEN_W - 70 - 96;
  int ax = -96, hx = SCREEN_W;
  for (int f = 1; f <= frames; f++) {
    int nax = -96 + (AX + 96) * f / frames, nhx = SCREEN_W - (SCREEN_W - HX) * f / frames;
    tft.fillRect(ax, LY, nax - ax, 96, col::card);
    tft.fillRect(nhx + 96, LY, hx - nhx, 96, col::card);
    drawLogo(tft, d.away.logo, nax, LY, 96, d.away.abbr);
    drawLogo(tft, d.home.logo, nhx, LY, 96, d.home.abbr);
    ax = nax, hx = nhx;
  }
  bigText(tft, "VS", SCREEN_W / 2, LY + 48, 100, col::muted, 0, BLACK, 1);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(col::text, col::card);
  tft.drawString(d.away.name, AX + 48, LY + 116, 4);
  tft.drawString(d.home.name, HX + 48, LY + 116, 4);
}

// The stadium at night, its name, and the teams flying in. `slow` holds each
// part longer. True if it was tapped away.
bool enterStadium(TFT_eSPI& tft, const LiveData& d, bool slow) {
  uint16_t homeC = homeWords(d);
  const uint16_t STEEL = rgb(60, 62, 72), FRAME = rgb(38, 40, 48), BEAM = rgb(52, 52, 38);
  const int towers[2] = {80, 400};

  // 1. Night: the light towers switch on bank by bank.
  tft.fillScreen(BLACK);
  for (int x : towers) {
    tft.fillRect(x - 4, 100, 8, 220, STEEL);
    tft.fillRoundRect(x - 44, 30, 88, 70, 6, FRAME);
  }
  leds::play(leds::Fx::Towers, rgb(255, 230, 170), 0, 70);
  leds::fieldPlay(leds::FieldFx::Banks, 0, 0, 70);
  for (int i = 0; i < 12; i++) {
    for (int x : towers) {
      int bx = x - 30 + (i % 4) * 20, by = 46 + (i / 4) * 20;
      tft.fillCircle(bx, by, 8, rgb(255, 245, 200));
      tft.fillCircle(bx, by, 4, WHITE);
    }
    if (wait(70)) return true;
  }
  for (int x : towers) {
    tft.fillTriangle(x, 100, x < 240 ? 140 : 160, 320, x < 240 ? 320 : 340, 320, BEAM);
  }
  if (wait(400)) return true;

  // 2. Floodlights on.
  leds::play(leds::Fx::Solid, WHITE);
  leds::fieldPlay(leds::FieldFx::Flood, 0, 0, 2500);  // floodlit, then down to game level
  tft.fillScreen(WHITE);
  delay(70);
  leds::play(leds::Fx::Solid, rgb(150, 140, 110));  // floodlit, waiting
  tft.fillScreen(col::card);

  // 3. WELCOME TO <STADIUM>, typed then wiped in.
  String w = "WELCOME TO";
  tft.setFreeFont(&Anton40);
  int wx = SCREEN_W / 2 - tft.textWidth(w) / 2;
  tft.setTextColor(col::muted);
  tft.setTextDatum(ML_DATUM);
  for (unsigned i = 0; i < w.length(); i++) {
    tft.drawString(w.substring(0, i + 1), wx, 62);
    delay(55);
  }
  tft.setTextFont(1);

  String name = d.venue.length() ? d.venue : String("THE STADIUM");
  name.toUpperCase();
  leds::play(leds::Fx::Wipe, homeC, rgb(150, 140, 110), 250);
  for (int x = 0; x <= SCREEN_W; x += 32) {
    tft.setViewport(0, 96, x, 110, false);
    bigText(tft, name, SCREEN_W / 2, 150, SCREEN_W - 16, homeC, 3);
    delay(15);
  }
  tft.resetViewport();
  String city = d.city + (d.region.length() ? ", " + d.region : "");
  city.toUpperCase();
  drawCentered(tft, city, 222, 4, col::text, col::card);
  if (wait(slow ? 4200 : 2200)) return true;

  // 4. Teams fly in from either side.
  tft.fillScreen(col::card);
  uint16_t awayLed, homeLed;
  teamPair(d, awayLed, homeLed);
  leds::play(leds::Fx::Curtains, awayLed, homeLed, 500);  // the teams run out
  leds::fieldPlay(leds::FieldFx::RunOut, awayLed, homeLed, 700);
  teamsFacing(tft, d, 14);
  return wait(slow ? 2600 : 700);
}

// The teams on screen, "KICKOFF!" underneath.
void kickoffFlash(TFT_eSPI& tft, const LiveData& d, const teams::Lore* homeLore) {
  uint16_t homeC = homeWords(d), awayLed, homeLed;
  teamPair(d, awayLed, homeLed);
  leds::play(leds::Fx::Blink, homeC, BLACK, 160);
  leds::fieldPlay(leds::FieldFx::Blink, WHITE, homeC, 160);
  for (int i = 0; i < 6; i++) {
    tft.fillRect(0, 186, SCREEN_W, 120, i % 2 ? col::card : homeC);
    bigText(tft, "KICKOFF!", SCREEN_W / 2, 246, SCREEN_W - 20,
            i % 2 ? homeC : textOn(homeC), 3, i % 2 ? BLACK : (textOn(homeC) == WHITE ? BLACK : WHITE));
    if (wait(160)) return;
  }
  leds::play(leds::Fx::Sparkle, homeC, awayLed);
  leds::fieldPlay(leds::FieldFx::Flood, 0, 0, 1500);
  if (homeLore && homeLore->kickoffLine) {  // "IT'S FOOTBALL TIME IN HOUSTON!"
    tft.fillRect(0, 186, SCREEN_W, 120, homeC);
    uint16_t fg = textOn(homeC);
    bigText(tft, homeLore->kickoffLine, SCREEN_W / 2, 246, SCREEN_W - 20, fg, 3,
            fg == WHITE ? BLACK : WHITE, 1);
    wait(2400);
    return;
  }
  wait(1500);
}

}  // namespace

void welcome(TFT_eSPI& tft, const LiveData& d, const teams::Lore* homeLore) {
  leds::Scope lights;  // stand LEDs back to normal when this ends
  if (!enterStadium(tft, d, false)) kickoffFlash(tft, d, homeLore);
}

void arrive(TFT_eSPI& tft, const LiveData& d) {
  leds::Scope lights;
  enterStadium(tft, d, true);
}

void kickoff(TFT_eSPI& tft, const LiveData& d, const teams::Lore* homeLore) {
  leds::Scope lights;
  uint16_t homeC = homeWords(d);
  strobe(tft, homeC, col::card, 5);
  tft.fillScreen(col::card);
  teamsFacing(tft, d, 1);
  kickoffFlash(tft, d, homeLore);
}

void halftimeIntro(TFT_eSPI& tft, const LiveData& d) {
  leds::Scope lights;  // stand LEDs back to normal when this ends
  uint16_t a, h;
  teamPair(d, a, h);
  leds::play(leds::Fx::Curtains, a, h, 300);
  for (int i = 1; i <= 12; i++) {
    int w = (SCREEN_W / 2) * i / 12;
    tft.fillRect(0, 0, w, SCREEN_H, a);
    tft.fillRect(SCREEN_W - w, 0, w, SCREEN_H, h);
    delay(25);
  }
  tft.fillRect(SCREEN_W / 2 - 3, 0, 6, SCREEN_H, WHITE);
  bigText(tft, "HALFTIME", SCREEN_W / 2, 140, SCREEN_W - 20, WHITE, 4, BLACK);
  bigText(tft, scoreLine(d), SCREEN_W / 2, 222, SCREEN_W - 40, WHITE, 2, BLACK, 2);
  wait(2800);
}

void victory(TFT_eSPI& tft, const LiveData& d, bool homeWon, const teams::Lore* lore) {
  leds::Scope lights;  // stand LEDs back to normal when this ends
  const LiveTeam& t = homeWon ? d.home : d.away;
  uint16_t c1 = vivid(t), c2 = secondary(t, c1);
  leds::fieldPlay(leds::FieldFx::Party, c1, c2);
  strobe(tft, c1, c2, 10);
  stripes(tft, c1, c2, 20);
  String line = lore && lore->winLine ? String(lore->winLine) : t.name + " win!";
  celebrationCard(tft, t, c1, c2, "VICTORY!", "FINAL:  " + scoreLine(d), line, 6000);
}

void marquee(TFT_eSPI& tft, int phase, uint16_t bg) {
  const int S = 16, M = 8;  // bulb spacing, distance from the edge
  const uint16_t LIT = rgb(255, 214, 90), DIM = rgb(78, 56, 22);
  int i = 0;
  auto bulb = [&](int x, int y) {
    bool lit = ((i - phase) % 3 + 3) % 3 == 0;
    if (lit) {
      tft.fillCircle(x, y, 4, LIT);
      tft.fillCircle(x - 1, y - 1, 1, WHITE);
    } else {
      tft.fillCircle(x, y, 4, bg);
      tft.fillCircle(x, y, 3, DIM);
    }
    i++;
  };
  // Clockwise from the top-left corner (96 bulbs, so the chase loops evenly).
  for (int x = M; x < SCREEN_W - M; x += S) bulb(x, M);
  for (int y = M; y < SCREEN_H - M; y += S) bulb(SCREEN_W - M, y);
  for (int x = SCREEN_W - M; x > M; x -= S) bulb(x, SCREEN_H - M);
  for (int y = SCREEN_H - M; y > M; y -= S) bulb(M, y);
}

}  // namespace fx
