#include "kickoff.h"

#include <vector>

#include "fx.h"
#include "leds.h"
#include "logos.h"
#include "net.h"
#include "teams.h"
#include "touch.h"
#include "ui.h"

namespace kickoff {
namespace {

constexpr uint32_t CARD_MS = 9000;
constexpr uint32_t POLL_MS = 15000;
constexpr uint32_t FLASH_MS = 90;         // cameras in the crowd
constexpr long OPENING_SECS = 5 * 60;     // switched on later than this: just the cards
constexpr long LATE_SECS = 15 * 60;

// The set: floodlight towers in the top corners, the crowd and the grass along
// the bottom, and the cards in between.
constexpr int CROWD_Y = 264, GRASS_Y = 286;
const Rect STAGE{0, 58, SCREEN_W, CROWD_Y - 62};
const Rect GEAR_TAP{400, 256, 80, 64};
constexpr int PHOTO = 96;

enum class Card : uint8_t { Stadium, Weather, AwayPlayers, HomePlayers, Numbers, Form, Prediction, Odds, Fact };

bool on = false, begun = false, delayed = false;
String readyFor;  // the game `data` and `facts` are about
LiveData data;
GameFacts facts;
time_t kickoffAt = 0;
std::vector<String> openings;
std::vector<Card> cards;
size_t cardIdx = 0;
int factIdx = 0;
uint32_t cardAt = 0, pollAt = 0, flashAt = 0, statusAt = 0;
int flashSeat = -1;
String statusShown;

uint16_t awayC, homeC;

// ------------------------------------------------------------------ the set --
uint32_t hashOf(uint32_t n) {
  n = (n ^ 61) ^ (n >> 16);
  n *= 9;
  n ^= n >> 4;
  n *= 0x27d4eb2d;
  return n ^ (n >> 15);
}

constexpr int SEAT_W = 8, SEATS = SCREEN_W / SEAT_W, SEAT_ROWS = 3;

void drawSeat(TFT_eSPI& tft, int seat, bool flash) {
  int row = seat / SEATS, x = (seat % SEATS) * SEAT_W + (row % 2 ? 4 : 0) + 3, y = CROWD_Y + 3 + row * 7;
  uint32_t h = hashOf(seat);
  // Away fans at one end, home fans at the other, a few neutrals.
  uint16_t shirt = h % 5 == 0 ? rgb(70, 78, 94) : (x < SCREEN_W / 2 ? awayC : homeC);
  int dark = 2 + (h >> 8) % 3;
  uint16_t c = rgb((uint8_t)(((shirt >> 11) << 3) * 2 / (dark + 2)), (uint8_t)((((shirt >> 5) & 63) << 2) * 2 / (dark + 2)),
                   (uint8_t)(((shirt & 31) << 3) * 2 / (dark + 2)));
  tft.fillCircle(x, y, 3, flash ? TFT_WHITE : c);
}

void drawTower(TFT_eSPI& tft, int x) {
  tft.fillRect(x - 2, 44, 4, 12, rgb(60, 62, 72));
  tft.fillRoundRect(x - 27, 8, 54, 38, 5, rgb(38, 40, 48));
  for (int i = 0; i < 8; i++) {
    int bx = x - 18 + (i % 4) * 12, by = 19 + (i / 4) * 16;
    tft.fillCircle(bx, by, 5, rgb(255, 245, 200));
    tft.fillCircle(bx, by, 2, TFT_WHITE);
  }
}

String statusText() {
  if (delayed) return "KICKOFF DELAYED";
  if (kickoffAt && time(nullptr) - kickoffAt > LATE_SECS) return "KICKOFF IS RUNNING LATE";
  return "WAITING FOR KICKOFF";
}

void drawStatus(TFT_eSPI& tft) {
  const int y = (GRASS_Y + SCREEN_H) / 2 + 1;
  String s = statusText();
  if (s != statusShown) {
    statusShown = s;
    // Mown stripes with yard lines.
    for (int x = 0; x < SCREEN_W; x += 48) tft.fillRect(x, GRASS_Y, 48, SCREEN_H - GRASS_Y, x / 48 % 2 ? rgb(24, 92, 44) : rgb(28, 106, 50));
    for (int x = 48; x < SCREEN_W; x += 48) tft.drawFastVLine(x, GRASS_Y, SCREEN_H - GRASS_Y, rgb(130, 176, 140));
    tft.setTextFont(4);
    int w = tft.textWidth(s) + 44;
    tft.fillRoundRect(SCREEN_W / 2 - w / 2, GRASS_Y + 4, w, 27, 6, rgb(10, 40, 20));
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(delayed ? col::gold : TFT_WHITE);
    tft.drawString(s, SCREEN_W / 2 + 10, y + 1, 4);
    tft.setTextFont(1);
    drawGearIcon(tft, 452, y, rgb(24, 92, 44));
  }
  // A light that blinks while we wait.
  tft.setTextFont(4);
  int x = SCREEN_W / 2 - tft.textWidth(s) / 2 - 6;
  tft.setTextFont(1);
  bool lit = millis() / 700 % 2;
  tft.fillCircle(x, y, 5, lit ? (delayed ? col::gold : col::live) : rgb(40, 60, 44));
}

void drawSet(TFT_eSPI& tft) {
  tft.fillScreen(col::card);
  drawTower(tft, 34);
  drawTower(tft, SCREEN_W - 34);
  tft.fillRect(0, CROWD_Y - 2, SCREEN_W, GRASS_Y - CROWD_Y + 2, rgb(12, 15, 22));
  for (int i = 0; i < SEATS * SEAT_ROWS; i++) drawSeat(tft, i, false);
  flashSeat = -1;
  statusShown = "";
  drawStatus(tft);
}

// ---------------------------------------------------------------- the cards --
void heading(TFT_eSPI& tft, String s) {
  s.toUpperCase();
  tft.fillRect(66, 4, SCREEN_W - 132, 50, col::card);
  fx::bigText(tft, s, SCREEN_W / 2, 29, SCREEN_W - 144, TFT_WHITE, 2, homeC, 1);
}

void small(TFT_eSPI& tft, const String& s, int x, int y, uint16_t c, int font = 2, int maxW = SCREEN_W) {
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(c, col::card);
  tft.drawString(fitText(tft, s, maxW, font), x, y, font);
}

void stadiumCard(TFT_eSPI& tft) {
  heading(tft, "Welcome to");
  String name = data.venue.length() ? data.venue : String("The stadium");
  name.toUpperCase();
  fx::bigText(tft, name, SCREEN_W / 2, 112, SCREEN_W - 24, homeC, 3);
  String city = data.city + (data.region.length() ? ", " + data.region : "");
  city.toUpperCase();
  small(tft, city, SCREEN_W / 2, 172, col::text, 4);
  String about = facts.grass == 1 ? "Natural grass" : facts.grass == 0 ? "Artificial turf" : "";
  if (data.indoor) about += about.length() ? "  -  Indoors" : "Indoors";
  if (data.tv.length()) about += (about.length() ? "  -  " : "") + String("Watch on ") + data.tv;
  small(tft, about, SCREEN_W / 2, 206, col::muted, 2);
  if (data.label.length()) small(tft, data.label, SCREEN_W / 2, 234, col::gold, 4, SCREEN_W - 40);
}

enum class Sky { None, Sun, Moon, PartSun, PartMoon, Cloud, Fog, Rain, Storm, Snow };

// AccuWeather's icon numbers.
Sky skyOf(int id, const char*& words) {
  switch (id) {
    case 1: words = "Sunny"; return Sky::Sun;
    case 2: words = "Mostly sunny"; return Sky::Sun;
    case 3: words = "Partly sunny"; return Sky::PartSun;
    case 4: words = "Some clouds"; return Sky::PartSun;
    case 5: words = "Hazy sunshine"; return Sky::PartSun;
    case 6: words = "Mostly cloudy"; return Sky::PartSun;
    case 7: words = "Cloudy"; return Sky::Cloud;
    case 8: words = "Overcast"; return Sky::Cloud;
    case 11: words = "Fog"; return Sky::Fog;
    case 12: case 13: case 14: case 39: case 40: words = "Showers"; return Sky::Rain;
    case 15: case 16: case 17: case 41: case 42: words = "Thunderstorms"; return Sky::Storm;
    case 18: words = "Rain"; return Sky::Rain;
    case 19: case 20: case 21: case 43: words = "Snow flurries"; return Sky::Snow;
    case 22: case 23: case 44: words = "Snow"; return Sky::Snow;
    case 24: words = "Ice"; return Sky::Snow;
    case 25: words = "Sleet"; return Sky::Snow;
    case 26: words = "Freezing rain"; return Sky::Rain;
    case 29: words = "Rain and snow"; return Sky::Snow;
    case 30: words = "Hot"; return Sky::Sun;
    case 31: words = "Cold"; return Sky::Cloud;
    case 32: words = "Windy"; return Sky::Cloud;
    case 33: words = "Clear"; return Sky::Moon;
    case 34: words = "Mostly clear"; return Sky::Moon;
    case 35: words = "Partly cloudy"; return Sky::PartMoon;
    case 36: words = "Some clouds"; return Sky::PartMoon;
    case 37: words = "Hazy moonlight"; return Sky::PartMoon;
    case 38: words = "Mostly cloudy"; return Sky::PartMoon;
    default: words = ""; return Sky::None;
  }
}

void drawSky(TFT_eSPI& tft, Sky s, int cx, int cy) {
  const uint16_t SUN = rgb(255, 200, 60), MOON = rgb(226, 230, 240), CLOUD = rgb(196, 206, 220),
                 DARK = rgb(120, 132, 152), DROP = rgb(90, 170, 255);
  bool part = s == Sky::PartSun || s == Sky::PartMoon;
  int sx = part ? cx + 20 : cx, sy = part ? cy - 18 : cy, r = part ? 24 : 32;
  if (s == Sky::Sun || s == Sky::PartSun) {
    for (int i = 0; i < 12; i++) {
      float a = i * PI / 6;
      tft.fillCircle(sx + cosf(a) * (r + 13), sy + sinf(a) * (r + 13), 3, SUN);
    }
    tft.fillCircle(sx, sy, r, SUN);
  } else if (s == Sky::Moon || s == Sky::PartMoon) {
    tft.fillCircle(sx, sy, r, MOON);
    tft.fillCircle(sx - r / 2, sy - r / 4, r * 5 / 6, col::card);
  }
  if (s == Sky::Sun || s == Sky::Moon || s == Sky::None) return;
  uint16_t c = s == Sky::Rain || s == Sky::Storm ? DARK : CLOUD;
  int y = part ? cy + 14 : cy - 6;
  tft.fillCircle(cx - 26, y + 4, 18, c);
  tft.fillCircle(cx - 2, y - 10, 25, c);
  tft.fillCircle(cx + 25, y + 3, 19, c);
  tft.fillRect(cx - 27, y + 4, 53, 19, c);
  if (s == Sky::Fog)
    for (int i = 0; i < 3; i++) tft.fillRoundRect(cx - 40 + i * 6, y + 30 + i * 9, 74, 4, 2, CLOUD);
  for (int i = 0; i < 4 && (s == Sky::Rain || s == Sky::Storm); i++) {
    if (s == Sky::Storm && (i == 1 || i == 2)) continue;
    int x = cx - 26 + i * 18;
    for (int k = 0; k < 3; k++) tft.drawLine(x + k, y + 30, x + k - 6, y + 46, DROP);
  }
  if (s == Sky::Storm) {
    tft.fillTriangle(cx + 6, y + 20, cx - 10, y + 40, cx + 2, y + 40, SUN);
    tft.fillTriangle(cx + 8, y + 34, cx - 5, y + 34, cx - 4, y + 56, SUN);
  }
  for (int i = 0; i < 5 && s == Sky::Snow; i++) tft.fillCircle(cx - 28 + i * 14, y + 34 + (i % 2) * 12, 4, TFT_WHITE);
}

void weatherCard(TFT_eSPI& tft) {
  heading(tft, data.indoor ? "Weather outside" : "Stadium weather");
  const char* words;
  Sky sky = skyOf(facts.sky, words);
  drawSky(tft, sky, 112, 144);
  String t = String(facts.temp);
  fx::bigText(tft, t, 246, 118, 150, TFT_WHITE, 4, homeC, 0);
  int cx = 246 + (t.length() * 34) / 2 + 14;
  tft.fillCircle(cx, 88, 8, TFT_WHITE);
  tft.fillCircle(cx, 88, 4, col::card);
  small(tft, words, 246, 180, col::text, 4, 200);
  auto stat = [&](int y, const char* label, const String& v) {
    small(tft, label, 406, y, col::muted, 2);
    small(tft, v, 406, y + 24, col::text, 4);
  };
  stat(82, "WIND GUSTS", String(facts.gust) + " mph");
  stat(142, "CHANCE OF RAIN", String(facts.rain) + "%");
  String note = data.indoor ? "But we're indoors, so no excuses."
                : facts.rain >= 50 ? "Hold on to that ball."
                : facts.gust >= 25 ? "The kickers won't like this wind."
                : facts.temp <= 32 ? "Wrap up warm out there."
                : facts.temp >= 88 ? "It's a hot one. Drink some water."
                                   : "";
  small(tft, note, SCREEN_W / 2, 230, col::gold, 4, SCREEN_W - 40);
}

void playersCard(TFT_eSPI& tft, bool home) {
  const LiveTeam& t = home ? data.home : data.away;
  const std::vector<Player>& ps = (home ? facts.home : facts.away).players;
  uint16_t c = home ? homeC : awayC;
  heading(tft, t.name + " stars");
  int n = min<int>(ps.size(), 4), pitch = n ? min(118, (SCREEN_W - 8) / n) : 0;
  for (int i = 0; i < n; i++) {
    const Player& p = ps[i];
    int cx = SCREEN_W / 2 + (int)((i - (n - 1) / 2.0f) * pitch), y = 64;
    drawLogo(tft, p.photo, cx - PHOTO / 2, y, PHOTO, p.position);
    tft.fillRect(cx - PHOTO / 2, y + PHOTO, PHOTO, 4, c);
    int bar = p.stats.indexOf('|');
    small(tft, p.name, cx, y + 116, col::text, 2, pitch - 4);
    small(tft, p.position, cx, y + 134, col::muted, 2);
    small(tft, bar < 0 ? p.stats : p.stats.substring(0, bar), cx, y + 158, col::gold, 2, pitch - 4);
    if (bar >= 0) small(tft, p.stats.substring(bar + 1), cx, y + 176, col::gold, 2, pitch - 4);
  }
}

// The season's numbers side by side, with bars.
void numbersCard(TFT_eSPI& tft) {
  heading(tft, "This season");
  struct {
    const char* label;
    float a, h;
  } rows[] = {{"POINTS A GAME", facts.away.points, facts.home.points},
              {"POINTS ALLOWED", facts.away.allowed, facts.home.allowed},
              {"YARDS A GAME", facts.away.yards, facts.home.yards},
              {"YARDS ALLOWED", facts.away.yardsAllowed, facts.home.yardsAllowed}};
  small(tft, data.away.abbr + (data.away.record.length() ? "  " + data.away.record : ""), 110, 74, col::text, 4);
  small(tft, data.home.abbr + (data.home.record.length() ? "  " + data.home.record : ""), 370, 74, col::text, 4);
  int y = 104;
  for (auto& r : rows) {
    if (r.a < 0 || r.h < 0) continue;
    small(tft, r.label, SCREEN_W / 2, y, col::muted, 2);
    float top = max(max(r.a, r.h), 0.1f);
    const int MAX = 146;
    int wa = MAX * r.a / top, wh = MAX * r.h / top;
    tft.fillRoundRect(172 - wa, y + 10, wa, 16, 4, awayC);
    tft.fillRoundRect(308, y + 10, wh, 16, 4, homeC);
    small(tft, String(r.a, 1), 206, y + 19, col::text, 2);
    small(tft, String(r.h, 1), 274, y + 19, col::text, 2);
    y += 39;
  }
}

void formCard(TFT_eSPI& tft) {
  heading(tft, "Last five games");
  for (int s = 0; s < 2; s++) {
    const LiveTeam& t = s ? data.home : data.away;
    const TeamForm& f = s ? facts.home : facts.away;
    int y = 66 + s * 98;
    drawLogo(tft, t.logo, 14, y - 4, 96, t.abbr);
    int n = min<int>(f.last.size(), 5);
    for (int i = 0; i < n; i++) {
      const TeamForm::Result& r = f.last[f.last.size() - n + i];
      int cx = 156 + i * 70;
      uint16_t c = r.result == 'W' ? col::accent : r.result == 'L' ? col::danger : col::panelHi;
      tft.fillRoundRect(cx - 24, y, 48, 42, 8, c);
      char w[2] = {r.result, 0};
      fx::bigText(tft, w, cx, y + 21, 48, TFT_WHITE, 0, 0, 2);
      small(tft, r.opponent, cx, y + 54, col::text, 2, 68);
      small(tft, r.score, cx, y + 72, col::muted, 2, 68);
    }
  }
}

void predictionCard(TFT_eSPI& tft) {
  heading(tft, "Who wins it?");
  drawLogo(tft, data.away.logo, 24, 66, 96, data.away.abbr);
  drawLogo(tft, data.home.logo, SCREEN_W - 120, 66, 96, data.home.abbr);
  int h = lroundf(facts.homeWin), a = 100 - h;
  fx::bigText(tft, String(a) + "%", 180, 114, 116, a >= h ? TFT_WHITE : col::muted, 3, awayC, 1);
  fx::bigText(tft, String(h) + "%", 302, 114, 116, h >= a ? TFT_WHITE : col::muted, 3, homeC, 1);
  const int x = 24, w = SCREEN_W - 48, split = w * a / 100;
  tft.fillRoundRect(x, 178, w, 20, 6, homeC);
  tft.fillRoundRect(x, 178, split, 20, 6, awayC);
  tft.fillRect(x + split - 2, 174, 4, 28, TFT_WHITE);
  small(tft, "ESPN's prediction", SCREEN_W / 2, 156, col::muted, 2);
}

// The betting board: a row for each team, the favourite's spread in gold.
void oddsCard(TFT_eSPI& tft) {
  const Odds& o = facts.odds;
  heading(tft, "The odds");
  const int X[3] = {196, 304, 412}, W = 100, H = 48;
  const char* const HEAD[3] = {"SPREAD", "TO WIN", "TOTAL"};
  for (int c = 0; c < 3; c++) small(tft, HEAD[c], X[c], 72, col::muted, 2);
  for (int s = 0; s < 2; s++) {
    const LiveTeam& t = s ? data.home : data.away;
    const int y = 108 + s * 58;
    const float spread = s ? o.homeSpread : -o.homeSpread;
    fx::bigText(tft, t.abbr, 78, y, 116, TFT_WHITE, 1, s ? homeC : awayC, 1);
    const String cell[3] = {o.line.length() ? odds::signedPoints(spread) : String("-"),
                            odds::moneyline(s ? o.homeMl : o.awayMl),
                            o.total > 0 ? (s ? "U " : "O ") + odds::points(o.total) : String("-")};
    for (int c = 0; c < 3; c++) {
      tft.fillRoundRect(X[c] - W / 2, y - H / 2, W, H, 8, col::panel);
      tft.setTextDatum(MC_DATUM);
      tft.setTextColor(c == 0 && spread < 0 ? col::gold : col::text, col::panel);
      tft.drawString(cell[c], X[c], y + 1, 4);
    }
  }
  String moved = odds::movement(o, data.away.abbr, data.home.abbr);
  if (moved.length()) small(tft, moved, SCREEN_W / 2, 220, col::muted, 4, SCREEN_W - 30);
}

const teams::Lore* loreOf(bool home) {
  return teams::find(data.league, home ? data.home.id : data.away.id);
}
int factCount(bool home) {
  const teams::Lore* l = loreOf(home);
  return l ? l->factCount : 0;
}

void factCard(TFT_eSPI& tft) {
  int n = factCount(true) + factCount(false);
  if (!n) return;
  bool home;
  const char* fact;
  int tries = 0;
  do {  // the lists also hold a few short chants, which aren't facts
    int i = factIdx++ % n;
    home = i < factCount(true);
    fact = loreOf(home)->facts[home ? i : i - factCount(true)];
  } while (strlen(fact) < 32 && ++tries < n);
  heading(tft, "Did you know?");
  drawLogo(tft, home ? data.home.logo : data.away.logo, 20, 110, 96, home ? data.home.abbr : data.away.abbr);
  int lines = min<int>(5, strlen(fact) / 24 + 1);  // centred beside the logo, near enough
  drawWrapped(tft, fact, 304, 158 - lines * 14, 330, 4, 28, 5, col::text, col::card);
}

void buildCards() {
  cards.clear();
  cards.push_back(Card::Stadium);
  if (facts.temp > -999) cards.push_back(Card::Weather);
  if (!facts.away.players.empty()) cards.push_back(Card::AwayPlayers);
  if (!facts.home.players.empty()) cards.push_back(Card::HomePlayers);
  if (facts.away.points >= 0 && facts.home.points >= 0) cards.push_back(Card::Numbers);
  if (!facts.away.last.empty() || !facts.home.last.empty()) cards.push_back(Card::Form);
  if (facts.homeWin >= 0) cards.push_back(Card::Prediction);
  if (facts.odds.any()) cards.push_back(Card::Odds);
  if (factCount(true) + factCount(false)) cards.push_back(Card::Fact);
}

void drawCard(TFT_eSPI& tft, bool wipe) {
  if (wipe) {  // a floodlight sweeps the last one away
    const int STEP = 24;
    for (int x = -STEP; x < SCREEN_W; x += STEP) {
      if (x >= 0) tft.fillRect(x, STAGE.y, STEP, STAGE.h, col::card);
      if (x + STEP < SCREEN_W) tft.fillRect(x + STEP, STAGE.y, STEP, STAGE.h, homeC);
      delay(8);
    }
  } else {
    tft.fillRect(STAGE.x, STAGE.y, STAGE.w, STAGE.h, col::card);
  }
  switch (cards[cardIdx % cards.size()]) {
    case Card::Stadium: stadiumCard(tft); break;
    case Card::Weather: weatherCard(tft); break;
    case Card::AwayPlayers: playersCard(tft, false); break;
    case Card::HomePlayers: playersCard(tft, true); break;
    case Card::Numbers: numbersCard(tft); break;
    case Card::Form: formCard(tft); break;
    case Card::Prediction: predictionCard(tft); break;
    case Card::Odds: oddsCard(tft); break;
    case Card::Fact: factCard(tft); break;
  }
  cardAt = millis();
}

// Player photos, fetched while the card before theirs is up.
void fetchPhotos() {
  Card next = cards[(cardIdx + 1) % cards.size()];
  if (next != Card::AwayPlayers && next != Card::HomePlayers) return;
  const std::vector<Player>& ps = (next == Card::HomePlayers ? facts.home : facts.away).players;
  for (size_t i = 0; i < ps.size() && i < 4; i++) ensureLogo(ps[i].photo, PHOTO);
}

void takeColours() {
  fx::teamPair(data, awayC, homeC);
  awayC = fx::brighten(awayC), homeC = fx::brighten(homeC);
}

// The stands in the teams' colours and the field lit, as during the game.
void lights() {
  leds::base(leds::Fx::Split, awayC, homeC);
  leds::fieldGame(leds::FieldSit());
}

// If ESPN can't be reached: what we already know about the game.
LiveData fromGame(const Game& g) {
  LiveData d;
  d.eventId = g.eventId, d.league = g.league, d.label = g.label, d.tv = g.tv, d.venue = g.venue;
  for (int s = 0; s < 2; s++) {
    const Side& from = s ? g.home : g.away;
    LiveTeam& t = s ? d.home : d.away;
    t.id = from.id, t.abbr = from.abbr, t.name = from.name, t.logo = from.logo, t.rank = from.rank;
    t.color = from.color ? from.color : s ? col::accent : col::panelHi;
  }
  return d;
}

void release() {
  for (const TeamForm* f : {&facts.away, &facts.home})
    for (const Player& p : f->players) dropLogo(p.photo, PHOTO);
  facts = GameFacts();
  data = LiveData();
  cards.clear();
  readyFor = "";
}

void crowd(TFT_eSPI& tft) {
  if (millis() - flashAt < FLASH_MS) return;
  flashAt = millis();
  if (flashSeat >= 0) drawSeat(tft, flashSeat, false);
  flashSeat = random(3) ? (int)random(SEATS * SEAT_ROWS) : -1;
  if (flashSeat >= 0) drawSeat(tft, flashSeat, true);
}

}  // namespace

void prepare(const Game& g) {
  if (readyFor == g.eventId) return;
  release();
  NetForeground fg;
  if (!fetchLive(g.league, g.eventId, data)) data = fromGame(g);
  fetchGameFacts(data, facts);
  for (int size : {96, 40})
    for (bool onBg : {false, true}) {  // the live view needs these too
      ensureLogo(data.away.logo, size, onBg);
      ensureLogo(data.home.logo, size, onBg);
    }
  readyFor = g.eventId;
  kickoffAt = g.start;
  begun = delayed = false;
  cardIdx = 0;
  takeColours();
  buildCards();
  Serial.printf("[kickoff] ready for %s, %d cards, heap %u, max block %u\n", g.eventId.c_str(), (int)cards.size(),
                ESP.getFreeHeap(), ESP.getMaxAllocHeap());
}

void begin(TFT_eSPI& tft, const Game& g) {
  if (readyFor != g.eventId) {
    showLoading(tft, "Heading to the stadium", "Kickoff is any minute now");
    prepare(g);
  }
  on = true;
  kickoffAt = g.start;
  if (!opened(g.eventId) && time(nullptr) - g.start < OPENING_SECS) {
    if (openings.size() >= 16) openings.erase(openings.begin());
    openings.push_back(g.eventId);
    Serial.printf("[kickoff] opening for %s\n", g.eventId.c_str());
    fx::roadTrip(tft, data);
    fx::arrive(tft, data);
    fx::anthem(tft);
  }
  pollAt = millis();  // straight away: it may have started meanwhile
  redraw(tft);
}

void redraw(TFT_eSPI& tft) {
  lights();
  drawSet(tft);
  drawCard(tft, false);
}

Tap tick(TFT_eSPI& tft, bool poll) {
  TouchPoint p;
  if (touchTapped(p)) return GEAR_TAP.contains(p.x, p.y) ? Tap::Settings : Tap::Other;
  crowd(tft);
  if (millis() - statusAt >= 350) {
    statusAt = millis();
    drawStatus(tft);
  }
  if (millis() - cardAt >= CARD_MS && cards.size() > 1) {
    cardIdx = (cardIdx + 1) % cards.size();
    drawCard(tft, true);
    fetchPhotos();
  }
  if (poll && (int32_t)(millis() - pollAt) >= 0) {
    LiveData d;
    if (fetchLive(data.league, readyFor, d) && !stillWaiting(d)) begun = d.state == "in";
    pollAt = millis() + POLL_MS;
  }
  return Tap::None;
}

bool showing(const String& id) { return on && id == readyFor; }
bool active() { return on; }
bool started() { return on && begun; }
bool opened(const String& id) {
  for (const String& o : openings)
    if (o == id) return true;
  return false;
}

bool stillWaiting(const LiveData& d) {
  bool late = d.statusName.indexOf("DELAY") >= 0;
  bool waiting = d.state == "pre" || (d.state == "in" && late && d.lastPlayId.isEmpty() && d.period <= 1);
  if (waiting) delayed = late;
  return waiting;
}

void stop() { on = false; }
void finish() {
  on = false;
  release();
}

void preview(TFT_eSPI& tft, const Game& g, bool mapOnly) {
  finish();
  prepare(g);
  kickoffAt = time(nullptr);
  fx::roadTrip(tft, data);
  if (!mapOnly) {
    fx::arrive(tft, data);
    fx::anthem(tft);
    fetchPhotos();
    redraw(tft);
    for (size_t left = cards.size(); left > 0;) {
      if (tick(tft, false) == Tap::None) {
        delay(5);
        continue;
      }
      if (--left == 0) break;
      fetchPhotos();
      cardIdx = (cardIdx + 1) % cards.size();
      drawCard(tft, true);
    }
  }
  leds::off();
  finish();
}

}  // namespace kickoff
