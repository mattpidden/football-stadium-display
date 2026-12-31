#include "dashboard.h"

#include <WiFi.h>

#include <algorithm>

#include "console.h"
#include "ota.h"
#include "demo.h"
#include "espn.h"
#include "net.h"
#include "leds.h"
#include "night.h"
#include "fx.h"
#include "gamepick.h"
#include "kickoff.h"
#include "picks.h"
#include "live.h"
#include "logos.h"
#include "offseason.h"
#include "pregame.h"
#include "time_util.h"
#include "touch.h"
#include "ui.h"

// Layout (480x320 landscape):
//   +---------------------------+------+
//   |                           | 2nd  |
//   |   the next game           +------+
//   |                           | 3rd  |
//   |   (or a tapped card's)    +------+
//   |                           | 4th  |
//   |                           +------+
//   |                           | +Add |
//   +---------------------------+------+
// One list in kickoff order: the favourites' next games and the picked games
// (see picks.h) mixed together. Only games on now or still to come: a favourite
// without one isn't shown. Whatever doesn't fit isn't shown until it's
// near the front. The Add game button sits right under the last one.

bool gameDay();
static bool offseasonTeams(std::vector<int>& teams);

namespace {

constexpr int BIG = 96;    // main-card logo size
constexpr int SMALL = 40;  // small-card logo size
constexpr uint32_t PIN_MS = 2 * 60 * 1000;  // tapped card stays big this long

const Favs* gFavs = nullptr;
Favs shownFavs;  // a copy of the favourites `data` was loaded for
FavData data[MAX_FAVS];
String lastSig[MAX_FAVS];

constexpr int MAX_SIDE = 3;  // cards beside the big one, above Add game

// What a card shows: a favourite, or a picked game.
struct Shown {
  int fav = 0;     // index into data, -1 for a picked game
  String eventId;  // the picked game's
  Shown() {}
  Shown(int f, const String& id) : fav(f), eventId(id) {}
  bool operator==(const Shown& o) const { return fav == o.fav && eventId == o.eventId; }
};
Shown shown;            // on the big card
Shown side[MAX_SIDE];   // beside it
int sideCount = 0;
// The picked game that's on the big card or the game-day screen, in the same
// form as a favourite's.
FavData pickData;
bool pinOn = false;  // a tapped side card is on the big card for a while
Shown pinned;
uint32_t pinnedAt = 0;
uint32_t lastTick = 0;
// Tapping the game-day screen shows the dashboard for a couple of minutes.
bool pregameSnoozed = false;
uint32_t pregameSnoozedAt = 0;
// Same for the off-season screen.
bool offSnoozed = false;
uint32_t offSnoozedAt = 0;

// What's currently drawn in the dynamic parts, so we only redraw changes.
struct MainMemo {
  int mode = -1;
  long vals[4] = {-1, -1, -1, -1};
} memo;
String smallMemo[MAX_SIDE];
String gamesMemo;
String pickSig;  // picked games' states and scores, to redraw on a change

bool isTeam(const Fav& f) { return f.kind == FavKind::NflTeam || f.kind == FavKind::CfbTeam; }

Rect mainRect() { return Rect{6, 6, 346, 308}; }
Rect smallRect(int slot) { return {358, (int16_t)(6 + slot * 78), 116, 72}; }
Rect gearRect() {
  Rect m = mainRect();
  return {(int16_t)(m.x + m.w - 44), m.y, 44, 40};
}
// Where a tap opens Settings: the main card's whole top-right corner, not
// just the icon (resistive touch is least accurate near the screen corners).
Rect gearTap() {
  Rect m = mainRect();
  return {(int16_t)(m.x + m.w - 84), 0, 84, 70};
}

long secsUntil(const Game& g) { return (long)(g.start - time(nullptr)); }

// Every game on now or still to come: live ones first, then by kickoff (a
// favourite's wins a tie). A favourite that's still loading goes last.
std::vector<Shown> upNext() {
  struct Item {
    Shown s;
    int group;
    time_t at;
  };
  std::vector<Item> items;
  auto put = [&](const Shown& s, const Game& g) {
    // Date known but not the time: count it as that evening.
    time_t at = g.timeValid ? g.start : g.start + 18 * 3600;
    bool live = g.state == "in";
    if (g.state == "post") return;
    if (!live && timeIsSet() && (long)(at - time(nullptr)) < -6 * 3600) return;  // long gone
    items.push_back({s, live ? 0 : 1, at});
  };
  auto have = [&](const String& eventId) {  // each game only once
    if (eventId.isEmpty()) return false;
    for (const Item& it : items) {
      if (it.s.fav >= 0 && data[it.s.fav].game.valid && data[it.s.fav].game.eventId == eventId) return true;
    }
    return false;
  };
  for (int i = 0; i < gFavs->count; i++) {
    const FavData& d = data[i];
    if (!d.loaded) items.push_back({Shown(i, ""), 2, 0});
    else if (d.game.valid && !have(d.game.eventId)) put(Shown(i, ""), d.game);
  }
  for (auto& e : picks::all()) {
    if (!have(e.eventId)) put(Shown(-1, e.eventId), e.view());
  }
  std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
    return a.group != b.group ? a.group < b.group : a.at < b.at;
  });
  std::vector<Shown> out;
  for (const Item& it : items) out.push_back(it.s);
  return out;
}

// Works out the cards. True if they changed.
bool arrange() {
  std::vector<Shown> list = upNext();
  Shown big(-1, "");  // nothing coming up
  if (!list.empty()) big = list[0];
  if (pinOn && (millis() - pinnedAt >= PIN_MS ||
                std::find(list.begin(), list.end(), pinned) == list.end())) pinOn = false;
  if (pinOn) big = pinned;
  bool changed = !(big == shown);
  shown = big;
  int n = 0;
  for (const Shown& s : list) {
    if (n == MAX_SIDE) break;
    if (s == shown) continue;
    changed |= n >= sideCount || !(side[n] == s);
    side[n++] = s;
  }
  changed |= n != sideCount;
  sideCount = n;
  return changed;
}

// The data behind a Shown. For a picked game this fills in pickData.
const FavData& dataFor(const Shown& s) {
  if (s.fav >= 0) return data[s.fav];
  int i = picks::indexOf(s.eventId);
  if (i >= 0) {
    pickData.game = picks::all()[i].view();
    const Game& g = pickData.game;
    pickData.color = fx::vivid(g.home.color, fx::vivid(g.away.color, col::accent));
    pickData.loaded = true;
  }
  return pickData;
}
bool nothingOn() { return shown.fav < 0 && shown.eventId.isEmpty(); }
const FavData& mainData() { return shown.fav >= 0 ? data[shown.fav] : pickData; }

// A summary of what's on screen for a favourite; if it changes we redraw.
String signature(const FavData& d) {
  const Game& g = d.game;
  return String(d.loaded) + g.valid + g.state + g.detail + (long)g.start + g.home.id +
         g.away.id + g.home.score + g.away.score + g.tv + d.message + d.record + odds::summary(g.odds);
}

void drawGear(TFT_eSPI& tft) {
  Rect r = gearRect();
  drawGearIcon(tft, r.x + 22, r.y + 20, col::card);
}

// ------------------------------------------------------------ main card --
// Dynamic area of the main card: countdown, or live/final score.
// The countdown is a row of scoreboard tiles (y 158..212) with labels below.
constexpr int TILE_Y = 160, TILE_H = 54, LABEL_Y = 226;

void drawMainDynamic(TFT_eSPI& tft, bool force) {
  Rect m = mainRect();
  const Game& g = mainData().game;
  if (nothingOn() || !mainData().loaded || !g.valid) return;
  int cx = m.x + m.w / 2;
  int top = m.y + 158, digitsY = m.y + TILE_Y + TILE_H / 2 + 1;

  long rem = secsUntil(g);
  int mode;  // 0 = d/h/m/s, 1 = ddd/h/m, 2 = message, 3 = score
  if (g.state == "in" || g.state == "post") mode = 3;
  else if (!timeIsSet() || !g.timeValid || rem <= 0) mode = 2;
  else mode = rem >= 100L * 86400 ? 1 : 0;

  int n = mode == 0 ? 4 : 3;
  int spacing = mode == 0 ? (m.w - 24) / 4 : (m.w - 24) / 3;
  int tileW = spacing - 10;
  auto tileX = [&](int i) { return cx + (int)((i - (n - 1) / 2.0f) * spacing); };

  if (force || mode != memo.mode) {
    tft.fillRect(m.x + 4, top, m.w - 8, LABEL_Y + 10 - (top - m.y), col::card);
    memo = MainMemo();
    memo.mode = mode;
    if (mode == 0 || mode == 1) {
      const char* labels[4] = {"DAYS", "HOURS", "MINUTES", "SECONDS"};
      for (int i = 0; i < n; i++) {
        int bx = tileX(i);
        tft.fillRoundRect(bx - tileW / 2, m.y + TILE_Y, tileW, TILE_H, 8, col::bg);
        tft.drawFastHLine(bx - tileW / 2 + 6, m.y + TILE_Y + TILE_H / 2, tileW - 12, col::card);  // flip-clock seam
        tft.setTextDatum(MC_DATUM);
        tft.setTextColor(col::muted, col::card);
        tft.drawString(labels[i], bx, m.y + LABEL_Y, 2);
      }
    }
  }

  if (mode == 0 || mode == 1) {
    long v[4] = {rem / 86400, rem % 86400 / 3600, rem % 3600 / 60, rem % 60};
    int digitW = tft.textWidth("0", 7);
    for (int i = 0; i < n; i++) {
      if (v[i] == memo.vals[i]) continue;
      char buf[6];
      snprintf(buf, sizeof(buf), (i == 0 && mode == 1) ? "%03ld" : "%02ld", v[i]);
      tft.setTextDatum(MC_DATUM);
      tft.setTextColor(i == 0 ? col::gold : col::text, col::bg);
      tft.setTextPadding(digitW * strlen(buf));
      tft.drawString(buf, tileX(i), digitsY, 7);
      tft.setTextPadding(0);
      tft.drawFastHLine(tileX(i) - tileW / 2 + 6, m.y + TILE_Y + TILE_H / 2, tileW - 12, col::card);
      memo.vals[i] = v[i];
    }
  } else if (mode == 2 && memo.vals[0] < 0) {
    const char* msg = !timeIsSet()       ? "SYNCING CLOCK..."
                      : !g.timeValid     ? "KICKOFF TIME TBD"
                                         : "KICKOFF SOON!";
    fx::bigText(tft, msg, cx, m.y + 190, m.w - 30, col::gold, 3, TFT_BLACK, 1);
    memo.vals[0] = 1;
  } else if (mode == 3 && memo.vals[0] < 0) {
    int ax = m.x + 24 + BIG / 2, hx = m.x + m.w - 24 - BIG / 2;
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(col::text, col::card);
    tft.drawString(g.away.score.length() ? g.away.score : "0", ax, digitsY, 7);
    tft.drawString(g.home.score.length() ? g.home.score : "0", hx, digitsY, 7);
    bool live = g.state == "in";
    if (live) {
      Rect badge{(int16_t)(cx - 30), (int16_t)(digitsY - 26), 60, 22};
      drawButton(tft, badge, "LIVE", col::live);
    }
    tft.setTextColor(live ? col::text : col::muted, col::card);
    tft.drawString(fitText(tft, g.detail, m.w - 2 * (BIG + 40), 2), cx, digitsY + 10, 2);
    memo.vals[0] = 1;
  }
}

// Logo with the college ranking as a gold badge on its corner.
void drawTeamLogo(TFT_eSPI& tft, const Side& s, int x, int y, bool badgeRight) {
  drawLogo(tft, s.logo, x, y, BIG, s.abbr);
  if (s.rank) {
    Rect b{(int16_t)(badgeRight ? x + BIG - 34 : x - 2), (int16_t)(y - 4), 36, 20};
    drawButton(tft, b, ("#" + String(s.rank)).c_str(), col::gold, TFT_BLACK, 2);
  }
}

void drawMainCard(TFT_eSPI& tft) {
  Rect m = mainRect();
  const bool pick = shown.fav < 0;
  const Fav f = pick ? Fav{} : gFavs->items[shown.fav];
  const bool team = !pick && isTeam(f);
  const FavData& d = mainData();
  const Game& g = d.game;
  int cx = m.x + m.w / 2;

  tft.fillRoundRect(m.x, m.y, m.w, m.h, 10, col::card);
  tft.fillRect(m.x + 12, m.y, m.w - 24, 5, nothingOn() || !d.loaded ? col::panelHi : d.color);
  drawGear(tft);
  memo = MainMemo();

  if (nothingOn()) {
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(col::text, col::card);
    tft.drawString("No upcoming games", cx, m.y + 116, 4);
    drawWrapped(tft, "Your teams have nothing scheduled. Tap Add game to count down to any NFL or college game.",
                cx, m.y + 146, m.w - 60, 2, 20, 3, col::muted, col::card);
    if (offSnoozed) {
      tft.setTextColor(col::gold, col::card);
      tft.drawString("Tap here to go back to the OFF-SEASON", cx, m.y + 288, 2);
    }
    return;
  }

  if (!d.loaded) {
    // Centred in the card (not the screen), wrapped to fit it.
    String msg = d.message.length() ? d.message : "Loading " + String(f.name) + "...";
    int top = m.y + m.h / 2 - (tft.textWidth(msg, 4) <= m.w - 32 ? 13 : 27);  // 1 or 2 lines
    drawWrapped(tft, msg, cx, top, m.w - 32, 4, 28, 2, col::muted, col::card);
    return;
  }

  // Event label ("WEEK 16", "CFP FIRST ROUND") in stadium type, with a
  // shadow in our team's colour.
  String label = g.label.length() ? g.label : String("NEXT GAME");
  label.toUpperCase();
  // "CFP QUARTERFINAL - VRBO FIESTA BOWL" is too long: keep the round, drop
  // the bowl (the stadium is on the card's bottom line anyway).
  int dash = label.indexOf(" - ");
  if (dash > 0 && !fx::bigTextFits(tft, label, m.w - 100)) label = label.substring(0, dash);
  uint16_t teamC = fx::vivid(d.color, col::accent);
  fx::bigText(tft, label, cx, m.y + 24, m.w - 100, TFT_WHITE, 2, teamC, 2);

  // Away @ home, logos either side.
  int ly = m.y + 46;
  int ax = m.x + 20, hx = m.x + m.w - 20 - BIG;
  drawTeamLogo(tft, g.away, ax, ly, false);
  drawTeamLogo(tft, g.home, hx, ly, true);
  // The betting line goes in the gap under the "@".
  const bool line = g.state == "pre" && g.odds.any();
  fx::bigText(tft, g.neutral ? "VS" : "@", cx, ly + BIG / 2 - (line ? 20 : 0), 80, col::muted, 0, TFT_BLACK, 1);
  tft.setTextDatum(MC_DATUM);
  if (line) {
    const int gap = hx - ax - BIG - 6;
    tft.setTextColor(col::gold, col::card);
    tft.drawString(g.odds.line, cx, ly + BIG / 2 + 16, tft.textWidth(g.odds.line, 4) <= gap ? 4 : 2);
    tft.setTextColor(col::muted, col::card);
    if (g.odds.total > 0) tft.drawString("O/U " + odds::points(g.odds.total), cx, ly + BIG / 2 + 37, 2);
  }
  tft.setTextColor(col::text, col::card);
  int nameW = (m.w - 16) / 2;
  for (int s = 0; s < 2; s++) {
    const Side& side = s ? g.home : g.away;
    String name = side.name;
    if (team && side.id == f.id && d.record.length()) name += " (" + d.record + ")";
    tft.drawString(fitText(tft, name, nameW, 2), (s ? hx : ax) + BIG / 2, ly + BIG + 8, 2);
  }

  // Kickoff + where to watch.
  tft.setTextColor(col::text, col::card);
  tft.drawString(fitText(tft, formatKickoff(g.start, g.timeValid), m.w - 20, 4), cx, m.y + 258, 4);
  String where = g.tv;
  if (g.venue.length()) where += (where.length() ? "  -  " : "") + g.venue;
  if ((pregameSnoozed || offSnoozed) && !pinOn) {
    // Peeking at the countdowns from the game-day / off-season screen: say how to get back.
    tft.setTextColor(col::gold, col::card);
    tft.drawString(pregameSnoozed ? "Tap here to go back to GAME DAY"
                                  : "Tap here to go back to the OFF-SEASON",
                   cx, m.y + 288, 2);
  } else {
    tft.setTextColor(col::muted, col::card);
    tft.drawString(fitText(tft, where, m.w - 20, 2), cx, m.y + 288, 2);
  }

  drawMainDynamic(tft, true);
}

// ----------------------------------------------------------- small cards --
String smallStatus(const Game& g, bool loaded) {
  if (!loaded) return "...";
  if (g.state == "in") return "LIVE " + g.away.score + "-" + g.home.score;
  if (!g.timeValid) return "TBD";
  if (!timeIsSet()) return "--";
  long rem = secsUntil(g);
  return rem > 0 ? formatCountdownShort(rem) : "Soon";
}

void drawSmallStatus(TFT_eSPI& tft, int slot, bool force) {
  const Shown& sh = side[slot];
  int pi = sh.fav < 0 ? picks::indexOf(sh.eventId) : -1;
  if (sh.fav < 0 && pi < 0) return;  // just ended: the next redraw drops it
  const Game g = pi >= 0 ? picks::all()[pi].view() : data[sh.fav].game;
  String s = smallStatus(g, pi >= 0 || data[sh.fav].loaded);
  if (!force && s == smallMemo[slot]) return;
  smallMemo[slot] = s;
  Rect r = smallRect(slot);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(g.state == "in" ? col::live : col::gold, col::card);
  tft.setTextPadding(r.w - 14);
  tft.drawString(s, r.x + r.w / 2 + 2, r.y + 61, 2);
  tft.setTextPadding(0);
}

// Both teams' logos, whatever put the game here (a favourite or a pick).
void drawSmallCard(TFT_eSPI& tft, int slot) {
  const Shown& sh = side[slot];
  int pi = sh.fav < 0 ? picks::indexOf(sh.eventId) : -1;
  if (sh.fav < 0 && pi < 0) return;
  const Game g = pi >= 0 ? picks::all()[pi].view() : data[sh.fav].game;
  Rect r = smallRect(slot);
  // ESPN's team pages leave out the two teams' colours: use the favourite's.
  uint16_t spare = pi >= 0 ? col::accent : fx::vivid(data[sh.fav].color, col::accent);
  uint16_t edge = !g.valid ? col::panelHi : fx::vivid(g.home.color, fx::vivid(g.away.color, spare));
  tft.fillRoundRect(r.x, r.y, r.w, r.h, 8, col::card);
  tft.fillRect(r.x, r.y + 10, 4, r.h - 20, edge);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(col::muted, col::card);
  if (g.valid) {
    drawLogo(tft, g.away.logo, r.x + 9, r.y + 5, SMALL, g.away.abbr);
    drawLogo(tft, g.home.logo, r.x + r.w - 5 - SMALL, r.y + 5, SMALL, g.home.abbr);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(col::muted, col::card);
    tft.drawString(g.neutral ? "vs" : "@", r.x + 60, r.y + 25, 2);
  } else {  // a favourite still loading
    tft.drawString(fitText(tft, gFavs->items[sh.fav].name, r.w - 14, 2), r.x + r.w / 2 + 2, r.y + 25, 2);
  }
  tft.drawFastHLine(r.x + 10, r.y + 50, r.w - 20, col::panel);
  drawSmallStatus(tft, slot, true);
}

// ------------------------------------------------------ add game button --
// Solid green with a big plus, so it doesn't look like one of the games.
void drawAddButton(TFT_eSPI& tft) {
  Rect r = smallRect(sideCount);
  int cx = r.x + r.w / 2;
  tft.fillRoundRect(r.x, r.y, r.w, r.h, 12, col::accent);
  tft.fillRoundRect(cx - 13, r.y + 21, 26, 6, 2, TFT_WHITE);
  tft.fillRoundRect(cx - 3, r.y + 11, 6, 26, 2, TFT_WHITE);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(TFT_WHITE, col::accent);
  tft.drawString("Add game", cx, r.y + 55, tft.textWidth("Add game", 4) <= r.w - 8 ? 4 : 2);
}

// -------------------------------------------------------------- refresh --
// The logo cache empties itself when it's full, which a weekend of picked
// games can do. Gets back any that are about to be drawn. Normally they're all
// there and this does nothing.
void ensureShownLogos() {
  if (nothingOn() || WiFi.status() != WL_CONNECTED) return;
  for (int pass = 0; pass < 2; pass++) {  // again, in case the first pass filled it
    for (int s = -1; s < sideCount; s++) {
      const FavData& d = dataFor(s < 0 ? shown : side[s]);
      if (!d.loaded || !d.game.valid) continue;
      ensureLogo(d.game.away.logo, s < 0 ? BIG : SMALL);
      ensureLogo(d.game.home.logo, s < 0 ? BIG : SMALL);
    }
  }
}

void drawAll(TFT_eSPI& tft) {
  leds::off();  // no game on: stand and field glow faintly
  if (pregameSnoozed && !gameDay()) pregameSnoozed = false;  // e.g. that game was unpicked
  std::vector<int> off;
  if (offSnoozed && !offseasonTeams(off)) offSnoozed = false;  // a game was picked
  arrange();
  ensureShownLogos();
  dataFor(shown);
  tft.fillScreen(col::bg);
  drawMainCard(tft);
  for (int s = 0; s < sideCount; s++) drawSmallCard(tft, s);
  drawAddButton(tft);
}

void ensureLogos(int i) {
  const FavData& d = data[i];
  if (d.teamLogo.length()) ensureLogo(d.teamLogo, BIG);  // the off-season screen
  if (d.game.valid) {
    for (const Side* s : {&d.game.away, &d.game.home}) {
      ensureLogo(s->logo, SMALL);
      ensureLogo(s->logo, BIG);
    }
  }
}

void scheduleNext(int i, bool ok) {
  const Game& g = data[i].game;
  uint32_t wait;
  if (!ok) wait = data[i].loaded ? 60 * 1000 : 20 * 1000;  // nothing on screen yet: retry sooner
  else if (data[i].oddsDue) wait = 5 * 1000;
  else if (g.valid && g.state == "in")
    // The live view polls this game itself (and asks for a refresh when it
    // ends), so this only needs to notice a game starting or another one.
    wait = live::following(g.eventId) ? 10 * 60 * 1000 : 60 * 1000;
  else if (g.valid && g.state == "pre" && timeIsSet() && secsUntil(g) < 15 * 60) wait = 60 * 1000;
  else if (g.valid && g.state == "post") wait = 5 * 60 * 1000;
  else wait = 15 * 60 * 1000;
  data[i].nextFetchMs = millis() + wait;
}

bool refresh(int i) {
  bool ok = fetchFavData(gFavs->items[i], data[i]);
  if (ok) ensureLogos(i);
  else if (!data[i].loaded) data[i].message = "Can't reach ESPN, retrying...";
  scheduleNext(i, ok);
  Serial.printf("[dash] %s: %s, heap %u\n", gFavs->items[i].name, ok ? "ok" : "FAILED",
                ESP.getFreeHeap());
  return ok;
}

// One picked game's latest from ESPN. A game that's over is dropped (unless
// the live view is still showing its final). Returns true if anything shown
// changed.
bool refreshPick(int i) {
  picks::Entry& e = picks::all()[i];
  Game g;
  bool ok = fetchEvent(e.league, e.eventId, g);
  Serial.printf("[dash] pick %s: %s %s\n", e.matchup().c_str(), ok ? "ok" : "FAILED",
                ok ? g.state.c_str() : "");
  long age = (long)(time(nullptr) - e.start);
  if ((ok && g.state == "post") || (!ok && timeIsSet() && age > 18 * 3600)) {
    if (!live::following(e.eventId)) {
      picks::remove(i, false);  // over by itself
      return true;
    }
  }
  uint32_t wait = 60 * 1000;
  if (ok) {
    e.game = g;
    e.loaded = true;
    for (const Side* s : {&g.away, &g.home}) {
      ensureLogo(s->logo, SMALL);
      ensureLogo(s->logo, BIG);
    }
    if (g.start && g.start != e.start) {
      e.start = g.start;  // kickoff moved
      picks::save();
    }
    long rem = (long)(g.start - time(nullptr));
    if (g.state == "pre" && rem > 15 * 60) wait = 15 * 60 * 1000;
    if (g.state == "in" && live::following(g.eventId)) wait = 10 * 60 * 1000;  // live view has it
    // On behind another game that's filling the screen: up to 9 of these at
    // once, and each check holds up the live view for a moment.
    else if (g.state == "in" && live::active()) wait = 3 * 60 * 1000;
  }
  e.nextFetchMs = millis() + wait;
  if (ok && pickData.game.eventId == g.eventId) pickData.game = e.view();  // on screen: new kickoff time
  return ok;
}

String picksSignature() {
  String s;
  for (auto& e : picks::all()) {
    s += e.eventId + e.game.state + e.game.away.score + e.game.home.score + (long)e.start +
         e.game.timeValid + e.game.tv + e.game.home.logo + odds::summary(e.game.odds) + ";";
  }
  return s;
}

// Games that can take over the screen, in priority order: picked games set
// ahead of favourites, then favourites (in their order), then other picked
// games. Live and not already finished.
bool liveCandidate(const Game& g) {
  return g.valid && g.state == "in" && g.eventId.length() && !live::finished(g.eventId);
}

const Game* liveGame() {
  for (int pass = 0; pass < 2; pass++) {
    for (auto& e : picks::all()) {
      if (e.aboveFavs == (pass == 0) && e.loaded && liveCandidate(e.game)) return &e.game;
    }
    if (pass == 0) {
      for (int i = 0; i < gFavs->count; i++) {
        if (liveCandidate(data[i].game)) return &data[i].game;
      }
    }
  }
  return nullptr;
}

// The kickoff show's downloads happen this long before it.
constexpr long PREPARE_SECS = 75;
// Updates and the overnight dimming keep this far clear of a kickoff.
constexpr long QUIET_SECS = 3 * 60 * 60;

// A favourite's or picked game that's on, or starts within QUIET_SECS.
bool gameSoon() {
  for (int i = 0; i < gFavs->count; i++) {
    const Game& g = data[i].game;
    if (!g.valid || g.state != "pre" || !g.timeValid || !timeIsSet()) continue;
    long rem = secsUntil(g);
    if (rem <= QUIET_SECS && rem > -45 * 60) return true;
  }
  for (auto& e : picks::all()) {
    if (e.loaded && e.game.state == "in") return true;
    long rem = (long)(e.start - time(nullptr));
    if (timeIsSet() && rem < QUIET_SECS && rem > -4 * 3600) return true;
  }
  return false;
}

// Picked games the person removed: stop the live view if it was showing one.
// True if it did (the dashboard needs drawing).
bool applyRemovals() {
  bool stopped = false;
  for (const String& id : picks::takeRemoved()) {
    if (live::following(id)) {
      live::stop();
      stopped = true;
    }
  }
  return stopped;
}

// After picking games: the schedule leaves out logos and venues, so fetch the
// new ones now, before they're drawn.
void loadNewPicks(TFT_eSPI& tft) {
  bool said = false;
  for (int i = (int)picks::all().size() - 1; i >= 0; i--) {
    const picks::Entry& e = picks::all()[i];
    if (e.loaded && e.game.home.logo.length()) continue;
    if (!said) showLoading(tft, "Adding it to the lineup", "Getting the game's details");
    said = true;
    NetForeground fg;
    refreshPick(i);
  }
  pickSig = picksSignature();
}

}  // namespace

std::vector<FavGame> dashboardFavGames() {
  std::vector<FavGame> out;
  if (!gFavs) return out;
  for (int i = 0; i < gFavs->count; i++) {
    if (data[i].loaded && data[i].game.valid) out.push_back({gFavs->items[i].name, data[i].game});
  }
  return out;
}

// A fun headline while each favourite loads ("FETCHING THE MIAMI ROSTER").
String loadingPhrase(const Fav& f, int i) {
  if (f.kind == FavKind::Cfp) return "Seeding the playoff bracket";
  if (f.kind == FavKind::NflPlayoffs) return "Drawing up the playoff picture";
  const char* const PHRASES[] = {
      "Fetching the %s roster", "Scouting %s", "Studying %s game film",
      "Checking the %s schedule", "Pumping up the %s footballs",
  };
  char buf[64];
  snprintf(buf, sizeof(buf), PHRASES[i % 5], f.name);
  return buf;
}

// The next game, if its kickoff is within the game-day window (half an hour).
bool gameDay(Shown& out) {
  if (!timeIsSet()) return false;
  for (const Shown& s : upNext()) {
    int pi = s.fav < 0 ? picks::indexOf(s.eventId) : -1;
    const Game g = pi >= 0 ? picks::all()[pi].view() : data[s.fav].game;
    if (!g.valid || g.state != "pre" || !g.timeValid || g.eventId.isEmpty()) continue;
    long rem = secsUntil(g);
    // Stays up past the scheduled time until ESPN says the game has started.
    if (rem <= pregame::WINDOW_SECS && rem > -45 * 60) {
      out = s;
      return true;
    }
  }
  return false;
}
bool gameDay() {
  Shown s;
  return gameDay(s);
}

// The off-season: every favourite is loaded and none plays for weeks, and no
// picked games. Fills `teams` with the team favourites to show.
static bool offseasonTeams(std::vector<int>& teams) {
  teams.clear();
  if (!gFavs || !timeIsSet() || !picks::all().empty()) return false;
  time_t now = time(nullptr);
  for (int i = 0; i < gFavs->count; i++) {
    const FavData& d = data[i];
    if (!d.loaded) return false;
    const Game& g = d.game;
    if (g.valid && (g.state == "in" || (g.state == "pre" && g.start - now < offseason::GAP_SECS)))
      return false;  // a game coming up: the dashboard's countdowns are the thing
    if (isTeam(gFavs->items[i])) teams.push_back(i);
  }
  return !teams.empty();
}

// Goes straight to the right screen, without flashing the dashboard first:
// a live game -> the live view (its loading screen, then the game), kickoff
// soon -> the game-day screen (drawn on the next loop pass).
static void showRightScreen(TFT_eSPI& tft) {
  if (const Game* lg = liveGame()) {
    if (!kickoff::showing(lg->eventId)) kickoff::stop();
    live::begin(*gFavs, *lg);
    live::redraw(tft);
  } else if (pregameSnoozed || !gameDay()) {
    std::vector<int> off;
    if (offSnoozed || !offseasonTeams(off)) drawAll(tft);  // else the loop draws the off-season
  }
}

void dashboardBegin(TFT_eSPI& tft, const Favs& favs) {
  NetForeground fg;  // loading screens: worth a retry
  gFavs = &favs;
  pinOn = false;
  live::stop();
  pregame::stop();
  kickoff::stop();
  for (int i = 0; i < favs.count; i++) {
    data[i] = FavData();
    showLoading(tft, loadingPhrase(favs.items[i], i), "Getting the next game");
    refresh(i);
    lastSig[i] = signature(data[i]);
  }
  picks::load();
  picks::takeRemoved();
  const int total = picks::all().size();
  for (int i = total - 1; i >= 0; i--) {  // backwards: finished ones are dropped
    showLoading(tft, "Checking the other games",
                "Picked game " + String(total - i) + " of " + String(total));
    refreshPick(i);
  }
  pickSig = picksSignature();
  shownFavs = favs;
  ota::appReady();  // a freshly installed update is confirmed once its downloads work too
  showRightScreen(tft);
}

void dashboardReload(TFT_eSPI& tft, const Favs& favs) {
  NetForeground fg;
  gFavs = &favs;
  pinOn = false;
  pregame::stop();
  if (!live::active()) kickoff::stop();
  applyRemovals();  // picked games removed in Settings
  loadNewPicks(tft);
  FavData old[MAX_FAVS];
  String oldSig[MAX_FAVS];
  for (int j = 0; j < shownFavs.count; j++) {
    old[j] = std::move(data[j]);
    oldSig[j] = lastSig[j];
  }
  showLoading(tft, "Updating your teams", "Back in a moment");
  for (int i = 0; i < favs.count; i++) {
    const Fav& f = favs.items[i];
    int j = -1;
    for (int k = 0; k < shownFavs.count && j < 0; k++) {
      const Fav& o = shownFavs.items[k];
      if (o.kind == f.kind && strcmp(o.id, f.id) == 0) j = k;
    }
    if (j >= 0) {  // still a favourite: keep what we have
      data[i] = std::move(old[j]);
      lastSig[i] = oldSig[j];
      ensureLogos(i);  // only downloads if the logo cache was cleared
    } else {
      data[i] = FavData();
      showLoading(tft, loadingPhrase(f, i), "Getting the next game");
      refresh(i);
      lastSig[i] = signature(data[i]);
    }
  }
  for (int i = favs.count; i < MAX_FAVS; i++) data[i] = FavData();
  shownFavs = favs;
  // A live game we're following stays on if it's still one to show.
  const Game* lg = liveGame();
  if (live::active() && !(lg && live::following(lg->eventId))) live::stop();
  if (live::active()) live::redraw(tft);
  else showRightScreen(tft);
}

bool dashboardQuiet() {
  return gFavs && !live::active() && !liveGame() && !gameSoon();
}

void dashboardRefreshAll() {
  if (!gFavs) return;
  for (int i = 0; i < gFavs->count; i++) data[i].nextFetchMs = millis();
  for (auto& e : picks::all()) e.nextFetchMs = millis();
}

void dashboardResume(TFT_eSPI& tft) {
  applyRemovals();  // e.g. the live game was unpicked in Settings
  loadNewPicks(tft);
  pregame::stop();  // the game-day screen redraws itself on the next pass
  offseason::stop();  // so does the off-season one
  if (!live::active()) kickoff::stop();  // and the wait for kickoff
  if (live::active()) live::redraw(tft);
  else if (pregameSnoozed || !gameDay()) drawAll(tft);
}

DashAction dashboardLoop(TFT_eSPI& tft) {
  int scene;
  if (consoleTakeDemo(scene)) {
    runPreviewScene(tft, scene);
    pregame::stop();  // redrawn on the next pass if it's still game time
    kickoff::stop();
    if (live::active()) live::redraw(tft);
    else drawAll(tft);
    return DashAction::None;
  }

  night::update(dashboardQuiet());  // overnight with no game: lights off, screen dim

  // Keep every favourite's next game up to date (one fetch per pass).
  bool changed = false, fetched = false;
  for (int i = 0; i < gFavs->count; i++) {
    if ((int32_t)(millis() - data[i].nextFetchMs) >= 0) {
      refresh(i);
      String sig = signature(data[i]);
      changed = sig != lastSig[i];
      lastSig[i] = sig;
      fetched = true;
      break;
    }
  }
  if (!fetched) {
    auto& list = picks::all();
    for (size_t i = 0; i < list.size(); i++) {
      if ((int32_t)(millis() - list[i].nextFetchMs) >= 0) {
        refreshPick(i);
        String sig = picksSignature();
        changed = sig != pickSig;
        pickSig = sig;
        break;
      }
    }
  }

  // A favourite is playing: the live view takes over the whole screen.
  const Game* lg = liveGame();
  if (lg && !live::following(lg->eventId)) {
    if (!kickoff::showing(lg->eventId)) kickoff::stop();  // a different game
    live::begin(*gFavs, *lg);
  }
  if (live::active()) {
    pregame::stop();
    live::Result r = live::tick(tft);
    if (r == live::Result::OpenSettings) return DashAction::OpenSettings;
    if (r == live::Result::Ended) {
      for (int i = 0; i < gFavs->count; i++) data[i].nextFetchMs = millis();  // pick up next games
      for (auto& e : picks::all()) e.nextFetchMs = millis();  // and drop a finished pick
      drawAll(tft);
    }
    return DashAction::None;
  }

  // Kickoff within half an hour: the game-day screen takes over. At kickoff
  // time it's off to the stadium, until the first play.
  if (pregameSnoozed && millis() - pregameSnoozedAt >= PIN_MS) pregameSnoozed = false;
  Shown pg;
  if (!pregameSnoozed && gameDay(pg)) {
    const FavData& d = dataFor(pg);
    const String id = d.game.eventId;
    const long rem = secsUntil(d.game);
    bool settings, peek;
    if (rem > 0) {
      kickoff::stop();  // e.g. it's been put back
      if (!pregame::showing(id)) pregame::begin(tft, *gFavs, d);
      pregame::Tap t = pregame::tick(tft);
      settings = t == pregame::Tap::Settings, peek = t == pregame::Tap::Other;
      if (rem <= PREPARE_SECS && t == pregame::Tap::None) kickoff::prepare(d.game);
    } else {
      pregame::stop();
      if (!kickoff::showing(id)) kickoff::begin(tft, d.game);
      kickoff::Tap t = kickoff::tick(tft, true);
      settings = t == kickoff::Tap::Settings, peek = t == kickoff::Tap::Other;
      if (kickoff::started()) {  // the live view takes it from here
        int i = pg.fav < 0 ? picks::indexOf(pg.eventId) : -1;
        if (pg.fav >= 0) data[pg.fav].game.state = "in";
        else if (i >= 0 && picks::all()[i].loaded) picks::all()[i].game.state = "in";
      }
    }
    if (settings) return DashAction::OpenSettings;
    if (peek) {  // a look at the dashboard for a couple of minutes
      pregameSnoozed = true;
      pregameSnoozedAt = millis();
      pregame::stop();
      kickoff::stop();
      drawAll(tft);
    }
    return DashAction::None;
  }
  if (pregame::active() || kickoff::active()) {
    pregame::stop();
    kickoff::finish();
    drawAll(tft);
    return DashAction::None;
  }

  // Weeks without a game: the off-season screen takes over.
  if (offSnoozed && millis() - offSnoozedAt >= PIN_MS) offSnoozed = false;
  static std::vector<int> off;
  if (!offSnoozed && offseasonTeams(off)) {
    if (!offseason::active()) offseason::begin(tft, *gFavs, data, off);
    else if (changed) offseason::begin(tft, *gFavs, data, off);  // keeps its news if same teams
    offseason::Tap t = offseason::tick(tft);
    if (t != offseason::Tap::None && night::wakeTap()) t = offseason::Tap::None;  // just wakes it
    if (t == offseason::Tap::Settings) return DashAction::OpenSettings;
    if (t == offseason::Tap::Other) {  // peek at the dashboard
      offSnoozed = true;
      offSnoozedAt = millis();
      offseason::stop();
      drawAll(tft);
    }
    return DashAction::None;
  }
  if (offseason::active()) {
    offseason::stop();
    drawAll(tft);
    return DashAction::None;
  }

  // Touch
  TouchPoint p;
  if (touchTapped(p)) {
    if (night::wakeTap()) return DashAction::None;  // a dimmed screen: this tap just wakes it
    if (gearTap().contains(p.x, p.y)) return DashAction::OpenSettings;
    if (smallRect(sideCount).contains(p.x, p.y)) {  // Add game
      gamepick::run(tft);
      applyRemovals();
      loadNewPicks(tft);
      showRightScreen(tft);
      return DashAction::None;
    }
    for (int s = 0; s < sideCount; s++) {
      if (smallRect(s).contains(p.x, p.y)) {
        pinned = side[s];
        pinOn = true;
        pinnedAt = millis();
        drawAll(tft);
        return DashAction::None;
      }
    }
    if (pinOn && mainRect().contains(p.x, p.y)) {
      pinOn = false;
      drawAll(tft);
      return DashAction::None;
    }
    if (pregameSnoozed && mainRect().contains(p.x, p.y)) {
      pregameSnoozed = false;  // the game-day screen comes back on the next pass
      return DashAction::None;
    }
    if (offSnoozed && mainRect().contains(p.x, p.y)) {
      offSnoozed = false;  // so does the off-season one
      return DashAction::None;
    }
  }

  if (changed) {
    drawAll(tft);
  } else if (millis() - lastTick >= 250) {
    lastTick = millis();
    if (arrange()) {  // a game kicked off or ended, or a tapped card's time is up
      drawAll(tft);
      return DashAction::None;
    }
    drawMainDynamic(tft, false);
    for (int s = 0; s < sideCount; s++) drawSmallStatus(tft, s, false);
  }
  return DashAction::None;
}
