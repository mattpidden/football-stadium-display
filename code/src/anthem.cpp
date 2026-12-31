#include <initializer_list>
#include <new>

#include "fx.h"
#include "leds.h"
#include "touch.h"
#include "ui.h"

// The national anthem: the flag waving in the sky (dawn, dusk, the rockets at
// night, then sunrise) and the words underneath, lit up as they're sung.
//
// The picture is worked out a few rows at a time, so it needs very little
// memory.
namespace fx {
namespace {

constexpr int SKY_H = 226, ROWS = 8;
constexpr int FLAG_X = 78, FLAG_Y = 26, FLAG_W = 336, FLAG_H = 177;  // 1.9 : 1
constexpr int CANTON_W = 134, CANTON_H = FLAG_H * 7 / 13;
constexpr int POLE_X = FLAG_X - 8;

constexpr float CLIMB = -0.1f;  // the jets' slope

// Every half line is two bars of the tune, so they all get the same time, a bit
// quicker than it's sung. The last two are held longer, as singers do.
constexpr uint32_t INTRO_MS = 3500, HALF_MS = 3200, HOLD_MS = 1400, OUTRO_MS = 2500;

// The first verse (Francis Scott Key, 1814), each line in two halves.
const char* const WORDS[][2] = {
    {"O SAY CAN YOU SEE,", "BY THE DAWN'S EARLY LIGHT,"},
    {"WHAT SO PROUDLY WE HAILED", "AT THE TWILIGHT'S LAST GLEAMING,"},
    {"WHOSE BROAD STRIPES AND BRIGHT STARS", "THROUGH THE PERILOUS FIGHT,"},
    {"O'ER THE RAMPARTS WE WATCHED,", "WERE SO GALLANTLY STREAMING?"},
    {"AND THE ROCKETS' RED GLARE,", "THE BOMBS BURSTING IN AIR,"},
    {"GAVE PROOF THROUGH THE NIGHT", "THAT OUR FLAG WAS STILL THERE;"},
    {"O SAY DOES THAT STAR-SPANGLED", "BANNER YET WAVE"},
    {"O'ER THE LAND OF THE FREE", "AND THE HOME OF THE BRAVE?"},
};
constexpr int LINES = sizeof(WORDS) / sizeof(WORDS[0]);
constexpr int ROCKETS = 4;   // the line with the fireworks
constexpr int FLYOVER = 13;  // the half line where the jets come over
constexpr int EAGLE = 14;    // and the one where the eagle flies in
constexpr uint32_t FLY_MS = 2500, EAGLE_MS = 7000;  // the jets crossing the screen, and the eagle

// When half line h starts. h = LINES * 2: when the singing ends.
constexpr uint32_t startOf(int h) {
  return INTRO_MS + h * HALF_MS + (h > LINES * 2 - 2 ? h - (LINES * 2 - 2) : 0) * HOLD_MS;
}

struct Rgb {
  float r, g, b;
};
Rgb blend(const Rgb& a, const Rgb& b, float t) {
  return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}
uint16_t pack(const Rgb& c, float f = 1) {
  auto ch = [&](float v) { return (uint8_t)constrain(v * f, 0.0f, 255.0f); };
  return rgb(ch(c.r), ch(c.g), ch(c.b));
}

// Mixes c into px, a = 0..255.
void fade(uint16_t& px, uint16_t c, int a) {
  auto ch = [&](int shift, int mask) {
    int was = (px >> shift) & mask;
    return (was + ((((c >> shift) & mask) - was) * a >> 8)) << shift;
  };
  px = ch(11, 31) | ch(5, 63) | ch(0, 31);
}

struct Pos {
  float x, y;
};

// The sky at the top and the horizon, for the intro and each line.
struct Sky {
  Rgb top, low;
};
const Sky SKIES[LINES + 1] = {
    {{8, 12, 34}, {52, 34, 74}},       // before dawn
    {{26, 34, 84}, {226, 122, 82}},    // dawn's early light
    {{40, 28, 82}, {214, 92, 60}},     // twilight
    {{16, 18, 52}, {92, 44, 78}},      // the perilous fight
    {{10, 14, 42}, {58, 36, 70}},
    {{4, 6, 20}, {54, 18, 24}},        // the rockets
    {{6, 9, 28}, {40, 32, 62}},        // through the night
    {{44, 78, 150}, {238, 158, 104}},  // sunrise
    {{46, 122, 206}, {174, 214, 240}},  // day
};

// Five-pointed star, 11 x 11.
const uint16_t STAR[11] = {0x020, 0x020, 0x070, 0x070, 0x7FF, 0x3FE, 0x1FC, 0x0F8, 0x1FC, 0x18C, 0x306};

struct Spark {
  int16_t x, y;
  uint16_t c;
  uint8_t a;  // how solid: they fade out into whatever's behind
};
constexpr int BURSTS = 5, ARMS = 26, TRAIL = 3, MAX_SPARKS = BURSTS * ARMS * TRAIL;
struct Burst {
  int16_t x, y;
  uint32_t at = 0;  // 0 = none
  uint8_t kind;
  float size;
};

// Where a burst's sparks are at time t. Returns how many.
int sparksOf(const Burst& b, uint32_t t, Spark* out) {
  if (!b.at || t < b.at) return 0;
  float p = (t - b.at) / 1500.0f;
  if (p >= 1) return 0;
  const Rgb kinds[] = {{255, 70, 60}, {255, 236, 200}, {110, 150, 255}};
  int n = 0;
  for (int i = 0; i < ARMS; i++) {
    float a = i * 2 * PI / ARMS + b.x, reach = b.size * (i % 2 ? 1.0f : 0.68f);
    for (int k = 0; k < TRAIL; k++) {
      float q = max(0.0f, p - k * 0.035f), out1 = 1 - (1 - q) * (1 - q) * (1 - q);
      float solid = min(1.0f, 1.25f * (1 - p)) * (1 - k * 0.3f);
      out[n++] = {(int16_t)(b.x + cosf(a) * reach * out1), (int16_t)(b.y + sinf(a) * reach * out1 + 34 * q * q),
                  pack(kinds[b.kind], p < 0.12f ? 1.6f : 1.1f), (uint8_t)(solid * 255)};
    }
  }
  return n;
}

// The eagle and the jets are made of triangles.
struct Tri {
  float x[3], y[3];
  uint16_t c;
};
constexpr int MAX_TRIS = 72, JETS = 5;
struct Shapes {
  Tri t[MAX_TRIS];
  int n = 0;
  float ox = 0, oy = 0, k = 1, tilt = 0;  // where the next ones go, their size and angle
  void place(float x, float y, float size, float angle) { ox = x, oy = y, k = size, tilt = angle; }
  void tri(float x0, float y0, float x1, float y1, float x2, float y2, uint16_t c) {
    if (n >= MAX_TRIS) return;
    const float px[3] = {x0, x1, x2}, py[3] = {y0, y1, y2}, cs = cosf(tilt), sn = sinf(tilt);
    for (int i = 0; i < 3; i++) {
      t[n].x[i] = ox + (px[i] * cs - py[i] * sn) * k;
      t[n].y[i] = oy + (px[i] * sn + py[i] * cs) * k;
    }
    t[n++].c = c;
  }
  // A shape with no hollows, as a fan from its first point.
  void fan(std::initializer_list<Pos> p, uint16_t c) {
    const Pos* q = p.begin();
    for (size_t i = 1; i + 1 < p.size(); i++) tri(q[0].x, q[0].y, q[i].x, q[i].y, q[i + 1].x, q[i + 1].y, c);
  }
};

// One wing, beating: `beat` goes round and round. Flying to the right.
void wing(Shapes& s, float beat, float dx, uint16_t arm, uint16_t feathers) {
  float up = sinf(beat), tip = sinf(beat - 0.7f);  // the tip follows the arm
  Pos a{16 + dx, -8}, b{-16 + dx, -3};
  Pos c{17 + dx, -8 - up * 40}, d{-25 + dx, -5 - up * 34};
  Pos e{0 + dx, -8 - up * 40 - tip * 46};
  s.fan({a, c, d, b}, arm);
  s.fan({c, e, d}, arm);
  for (int i = 0; i < 6; i++) {  // spread feathers along the back edge
    float f = i / 5.0f;
    Pos r{c.x + (d.x - c.x) * (0.3f + f * 0.7f), c.y + (d.y - c.y) * (0.3f + f * 0.7f)};
    Pos q{e.x + (d.x - e.x) * f, e.y + (d.y - e.y) * f};
    s.tri(r.x, r.y, q.x + 5, q.y, q.x - 14 - 6 * (1 - f), q.y - tip * 9 * (1 - f) + 3, feathers);
  }
  s.fan({b, d, {d.x - 9, d.y + up * 8 + 3}, {b.x - 8, b.y + 3}}, feathers);
}

void eagle(Shapes& s, float x, float y, float size, float tilt, float beat) {
  const uint16_t BROWN = rgb(92, 58, 34), DARK = rgb(58, 36, 22), FAR = rgb(46, 30, 20), SNOW = rgb(250, 250, 246),
                 GOLD = rgb(255, 190, 40);
  s.place(x, y, size, tilt);
  wing(s, beat + 0.15f, 9, FAR, FAR);
  s.fan({{-30, -5}, {-62, -9}, {-68, 0}, {-64, 10}, {-22, 9}}, SNOW);                                // tail
  s.fan({{-6, 8}, {-16, 20}, {-9, 22}, {4, 10}}, GOLD);                                               // talons
  s.fan({{-36, -3}, {-12, -12}, {18, -13}, {34, -7}, {31, 5}, {10, 13}, {-16, 11}}, BROWN);           // body
  s.fan({{20, -13}, {32, -18}, {45, -16}, {51, -8}, {46, 0}, {33, 6}, {25, 2}}, SNOW);                // head
  s.fan({{48, -13}, {60, -8}, {62, 0}, {56, -3}, {48, -3}}, GOLD);                                    // beak
  s.fan({{41, -12}, {46, -11}, {45, -7}, {41, -8}}, TFT_BLACK);                                       // eye
  wing(s, beat, 0, BROWN, DARK);
}

void jet(Shapes& s, float x, float y, float tilt) {
  const uint16_t HULL = rgb(196, 204, 216), SHADE = rgb(120, 130, 148), GLASS = rgb(40, 60, 100);
  s.place(x, y, 1, tilt);
  s.fan({{4, 0}, {-14, -13}, {-19, -13}, {-11, 0}, {-19, 13}, {-14, 13}}, SHADE);  // wings
  s.fan({{-14, 0}, {-21, -7}, {-24, -7}, {-21, 0}, {-24, 7}, {-21, 7}}, SHADE);    // tail
  s.fan({{22, 0}, {8, -4}, {-22, -3}, {-22, 3}, {8, 4}}, HULL);
  s.fan({{13, 0}, {7, -2}, {2, 0}, {7, 2}}, GLASS);
}

struct Scene {
  Shapes shapes;
  float jetX[JETS], jetY[JETS];
  bool jets = false;
  uint16_t flag[3][16];  // red, white, blue: dark to light
  int8_t dy[FLAG_W];     // how far each column has rippled
  uint8_t shade[FLAG_W];
  uint16_t band[SCREEN_W * ROWS];
  Spark sparks[MAX_SPARKS];
  Burst bursts[BURSTS];
};

void drawSky(TFT_eSPI& tft, Scene& s, uint32_t t, const Sky& sky, float starlight) {
  const float w = t / 1000.0f;
  for (int u = 0; u < FLAG_W; u++) {
    float f = u / (float)FLAG_W, loose = 0.25f + 0.75f * f;  // held still at the pole
    float a = f * 11.5f - w * 5.2f, b = f * 6.1f - w * 3.1f;
    s.dy[u] = (int8_t)lroundf((sinf(a) * 7 + sinf(b) * 5) * loose * (f < 0.04f ? f / 0.04f : 1));
    s.shade[u] = (uint8_t)constrain(10.5f + (cosf(a) * 3.6f + cosf(b) * 1.8f) * loose, 0.0f, 15.0f);
  }
  int nSparks = 0;
  for (const Burst& b : s.bursts) nSparks += sparksOf(b, t, s.sparks + nSparks);

  for (int top = 0; top < SKY_H; top += ROWS) {
    int rows = min(ROWS, SKY_H - top);
    for (int r = 0; r < rows; r++) {
      const int y = top + r;
      uint16_t* line = s.band + r * SCREEN_W;
      uint16_t back = pack(blend(sky.top, sky.low, y / (float)SKY_H));
      for (int x = 0; x < SCREEN_W; x++) line[x] = back;
      if (starlight > 0.05f && y < 170) {  // a few stars, always in the same places
        uint32_t h = y * 2654435761u;
        if ((h >> 28) < 5) line[(h >> 8) % SCREEN_W] = pack({230, 235, 255}, starlight * (0.4f + ((h >> 20) & 7) / 12.0f));
      }
      if (y >= 12) {  // the pole and its gold ball
        for (int x = POLE_X; x < POLE_X + 6; x++) line[x] = x == POLE_X + 1 ? rgb(232, 236, 242) : rgb(150, 156, 168);
      }
      int dy = y - 10;
      if (abs(dy) <= 7) {
        int half = sqrtf(49 - dy * dy);
        for (int x = POLE_X + 3 - half; x <= POLE_X + 3 + half; x++) line[x] = col::gold;
      }
      if (y < FLAG_Y - 13 || y >= FLAG_Y + FLAG_H + 13) continue;
      for (int u = 0; u < FLAG_W; u++) {
        int v = y - FLAG_Y - s.dy[u];
        if (v < 0 || v >= FLAG_H) continue;
        int ink = v * 13 / FLAG_H % 2;  // red first
        if (u < CANTON_W && v < CANTON_H) {
          ink = 2;
          // Nine rows of stars, 6 and 5 by turns, on a 12 x 10 grid.
          int gx = (u * 12 + CANTON_W / 2) / CANTON_W, gy = (v * 10 + CANTON_H / 2) / CANTON_H;
          if (gx >= 1 && gx <= 11 && gy >= 1 && gy <= 9 && (gx + gy) % 2 == 0) {
            int sx = u - gx * CANTON_W / 12 + 5, sy = v - gy * CANTON_H / 10 + 5;
            if (sx >= 0 && sx < 11 && sy >= 0 && sy < 11 && (STAR[sy] >> (10 - sx) & 1)) ink = 1;
          }
        }
        line[FLAG_X + u] = s.flag[ink][s.shade[u]];
      }
    }
    if (s.jets) {  // red, white and blue smoke, spreading and fading behind each jet
      const uint16_t SMOKE[3] = {rgb(230, 30, 50), TFT_WHITE, rgb(50, 90, 240)};
      for (int j = 0; j < JETS; j++) {
        int tail = min<int>(SCREEN_W, s.jetX[j] - 20);
        for (int x = 0; x < tail; x++) {
          float back = s.jetX[j] - 20 - x, half = 2 + min(6.0f, back * 0.03f);
          int solid = 225 - (int)(back * 0.42f);
          if (solid <= 0) continue;
          float mid = s.jetY[j] - (back + 20) * CLIMB + sinf(x * 0.07f + j) * min(1.5f, back * 0.01f);
          for (int y = max(top, (int)(mid - half)); y <= min(top + rows - 1, (int)(mid + half)); y++)
            fade(s.band[(y - top) * SCREEN_W + x], SMOKE[j % 3 == 0 ? 0 : j % 3 == 1 ? 1 : 2], solid);
        }
      }
    }
    for (int i = 0; i < s.shapes.n; i++) {
      const Tri& q = s.shapes.t[i];
      int y0 = max<int>(top, floorf(min(q.y[0], min(q.y[1], q.y[2]))));
      int y1 = min<int>(top + rows - 1, ceilf(max(q.y[0], max(q.y[1], q.y[2]))));
      for (int y = y0; y <= y1; y++) {
        float at = y + 0.5f, lo = 1e6f, hi = -1e6f;
        for (int e = 0; e < 3; e++) {
          int f = (e + 1) % 3;
          if ((q.y[e] <= at) == (q.y[f] <= at)) continue;
          float x = q.x[e] + (at - q.y[e]) / (q.y[f] - q.y[e]) * (q.x[f] - q.x[e]);
          lo = min(lo, x), hi = max(hi, x);
        }
        for (int x = max<int>(0, lroundf(lo)); x < min<int>(SCREEN_W, lroundf(hi)); x++)
          s.band[(y - top) * SCREEN_W + x] = q.c;
      }
    }
    for (int i = 0; i < nSparks; i++) {
      const Spark& k = s.sparks[i];
      for (int y = max(k.y - 1, top); y <= min(k.y + 1, top + rows - 1); y++)
        for (int x = max(k.x - 1, 0); x <= min(k.x + 1, SCREEN_W - 1); x++)
          fade(s.band[(y - top) * SCREEN_W + x], k.c, k.a);
    }
    tft.pushImage(0, top, SCREEN_W, rows, s.band);
  }
}

void words(TFT_eSPI& tft, const char* a, const char* b, int lit) {
  tft.fillRect(0, SKY_H + 3, SCREEN_W, SCREEN_H - SKY_H - 3, col::card);
  const uint16_t off = rgb(92, 104, 124);
  bigText(tft, a, SCREEN_W / 2, 254, SCREEN_W - 16, lit == 0 ? TFT_WHITE : off, 0, 0, 2);
  bigText(tft, b, SCREEN_W / 2, 294, SCREEN_W - 16, lit == 1 ? TFT_WHITE : off, 0, 0, 2);
}

}  // namespace

void anthem(TFT_eSPI& tft) {
  leds::Scope lights;
  leds::play(leds::Fx::Anthem);
  leds::fieldPlay(leds::FieldFx::Anthem);
  Scene* s = new (std::nothrow) Scene;  // ~13 KB while it plays
  tft.fillScreen(col::card);
  tft.fillRect(0, SKY_H, SCREEN_W / 3, 3, rgb(200, 30, 50));
  tft.fillRect(SCREEN_W / 3, SKY_H, SCREEN_W / 3, 3, TFT_WHITE);
  tft.fillRect(SCREEN_W * 2 / 3, SKY_H, SCREEN_W / 3, 3, rgb(50, 80, 190));
  words(tft, "PLEASE RISE", "FOR THE NATIONAL ANTHEM", 1);
  if (s) {
    const Rgb inks[3] = {{214, 28, 54}, {255, 255, 255}, {52, 66, 140}};
    for (int c = 0; c < 3; c++)
      for (int i = 0; i < 16; i++) s->flag[c][i] = pack(inks[c], 0.5f + i * 0.0355f);
  }

  const bool swap = tft.getSwapBytes();
  tft.setSwapBytes(true);
  const uint32_t t0 = millis(), END = startOf(LINES * 2) + OUTRO_MS;
  int shown = -1;
  bool over = false;
  uint32_t nextBurst = 0;
  TouchPoint p;
  for (uint32_t t = 0; t < END && !touchTapped(p); t = millis() - t0) {
    int half = shown;
    while (half + 1 < LINES * 2 && t >= startOf(half + 1)) half++;
    int line = half < 0 ? -1 : half / 2;
    if (half != shown) {
      shown = half;
      words(tft, WORDS[line][0], WORDS[line][1], half % 2);
      if (half == ROCKETS * 2) {
        leds::play(leds::Fx::Sparkle, rgb(220, 30, 40), rgb(60, 90, 230));
        leds::fieldPlay(leds::FieldFx::Party, rgb(200, 20, 30), rgb(30, 50, 200));
      } else if (half == ROCKETS * 2 + 2) {
        leds::play(leds::Fx::Anthem);
        leds::fieldPlay(leds::FieldFx::Anthem);
      } else if (half == FLYOVER) {
        leds::play(leds::Fx::Comet, 0, rgb(20, 30, 110), 1800);
      } else if (half == FLYOVER + 1) {
        leds::play(leds::Fx::Anthem);
      } else if (half == LINES * 2 - 1) {
        leds::play(leds::Fx::Sparkle, rgb(220, 30, 40), rgb(60, 90, 230));
      }
    }
    if (!over && t >= startOf(LINES * 2)) {
      over = true;
      tft.fillRect(0, SKY_H + 3, SCREEN_W, SCREEN_H - SKY_H - 3, col::card);
      bigText(tft, "LET'S PLAY FOOTBALL!", SCREEN_W / 2, 276, SCREEN_W - 16, TFT_WHITE, 3, rgb(200, 30, 50), 1);
    }
    if (!s) {  // no memory for the picture: the words and lights carry on
      delay(20);
      continue;
    }
    // The sky changes over the first part of each line.
    float into = line < 0 ? 0 : min(1.0f, (t - startOf(line * 2)) / 1600.0f);
    const Sky &from = SKIES[max(0, line)], &to = SKIES[line + 1];
    Sky sky{blend(from.top, to.top, into), blend(from.low, to.low, into)};
    float starlight = constrain(1 - (sky.top.b - 20) / 50, 0.0f, 1.0f);
    bool finale = half == LINES * 2 - 1;
    if ((line == ROCKETS || finale) && t >= nextBurst) {
      for (Burst& b : s->bursts) {
        if (b.at && t < b.at + 1500) continue;
        b.x = random(20, SCREEN_W - 20), b.y = random(24, 130), b.at = t, b.kind = random(3), b.size = random(46, 86);
        break;
      }
      nextBurst = t + random(260, 480);
    }
    s->shapes.n = 0;
    // The flyover: five jets in a V.
    float fly = ((float)t - startOf(FLYOVER)) / FLY_MS;
    s->jets = fly >= 0 && fly < 1.9f;
    for (int j = 0; j < JETS && s->jets; j++) {
      int wide = (j + 1) / 2 * (j % 2 ? -1 : 1);  // 0, -1, 1, -2, 2
      s->jetX[j] = -20 + fly * 640 - abs(wide) * 34;
      s->jetY[j] = 92 + wide * 27 + s->jetX[j] * CLIMB;
      if (s->jetX[j] < SCREEN_W + 30) jet(s->shapes, s->jetX[j], s->jetY[j], atanf(CLIMB));
    }
    // The eagle swoops in low, climbs past the flag and away.
    float e = ((float)t - startOf(EAGLE) - 1000) / EAGLE_MS;
    if (e >= 0 && e < 1) {
      float x = -110 + e * 700, dip = sinf(e * PI);
      float glide = constrain((0.24f - fabsf(e - 0.5f)) * 9, 0.0f, 1.0f);  // wings held up in the middle
      float beat = t / 105.0f;
      if (glide > 0) beat = beat * (1 - glide) + 1.75f * glide + sinf(t / 260.0f) * 0.16f;
      eagle(s->shapes, x, 84 + dip * 58, 1.0f + dip * 0.45f, cosf(e * PI) * 0.32f, beat);
    }
    drawSky(tft, *s, t, sky, starlight);
  }
  tft.setSwapBytes(swap);
  delete s;
}

}  // namespace fx
