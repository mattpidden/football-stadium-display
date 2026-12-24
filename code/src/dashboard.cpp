#include "dashboard.h"

#include "console.h"
#include "ota.h"
#include "demo.h"
#include "espn.h"
#include "leds.h"
#include "fx.h"
#include "live.h"
#include "logos.h"
#include "pregame.h"
#include "time_util.h"
#include "touch.h"
#include "ui.h"

// Layout (480x320 landscape):
//   +---------------------------+------+
//   |                           | #2   |
//   |   #1 favourite            +------+
//   |   (or a live game,        | #3   |
//   |    or a tapped team)      +------+
//   |                           | #4   |
//   |                           +------+
//   |                           | #5   |
//   +---------------------------+------+
// With a single favourite the big card uses the full width.

namespace {

constexpr int BIG = 96;    // main-card logo size
constexpr int SMALL = 40;  // small-card logo size
constexpr uint32_t PIN_MS = 2 * 60 * 1000;  // tapped card stays big this long

const Favs* gFavs = nullptr;
FavData data[MAX_FAVS];
String lastSig[MAX_FAVS];

int mainIdx = 0;
int pinned = -1;
uint32_t pinnedAt = 0;
int slotIdx[MAX_FAVS];
int slotCount = 0;
uint32_t lastTick = 0;
// Tapping the game-day screen shows the dashboard for a couple of minutes.
bool pregameSnoozed = false;
uint32_t pregameSnoozedAt = 0;

// What's currently drawn in the dynamic parts, so we only redraw changes.
struct MainMemo {
  int mode = -1;
  long vals[4] = {-1, -1, -1, -1};
} memo;
String smallMemo[MAX_FAVS];

bool isTeam(const Fav& f) { return f.kind == FavKind::NflTeam || f.kind == FavKind::CfbTeam; }

Rect mainRect() {
  return gFavs->count == 1 ? Rect{6, 6, 468, 308} : Rect{6, 6, 346, 308};
}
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

// Which favourite gets the big card: a tapped one, else the first live
// game, else favourite #1.
int pickMain() {
  if (pinned >= 0 && millis() - pinnedAt < PIN_MS) return pinned;
  pinned = -1;
  for (int i = 0; i < gFavs->count; i++) {
    if (data[i].game.valid && data[i].game.state == "in") return i;
  }
  return 0;
}

long secsUntil(const Game& g) { return (long)(g.start - time(nullptr)); }

// A summary of what's on screen for a favourite; if it changes we redraw.
String signature(const FavData& d) {
  const Game& g = d.game;
  return String(d.loaded) + g.valid + g.state + g.detail + (long)g.start + g.home.id +
         g.away.id + g.home.score + g.away.score + g.tv + d.message + d.record;
}

void drawGear(TFT_eSPI& tft) {
  Rect r = gearRect();
  drawGearIcon(tft, r.x + 22, r.y + 20, col::card);
}

// "@ BUF" / "vs BUF" from our team's point of view.
String opponentLine(const Fav& f, const Game& g) {
  if (!isTeam(f)) return g.away.abbr + (g.neutral ? " v " : " @ ") + g.home.abbr;
  bool weAreHome = g.home.id == f.id;
  const Side& opp = weAreHome ? g.away : g.home;
  return String(weAreHome || g.neutral ? "vs " : "@ ") + opp.abbr;
}

// ------------------------------------------------------------ main card --
// Dynamic area of the main card: countdown, or live/final score.
// The countdown is a row of scoreboard tiles (y 158..212) with labels below.
constexpr int TILE_Y = 160, TILE_H = 54, LABEL_Y = 226;

void drawMainDynamic(TFT_eSPI& tft, bool force) {
  Rect m = mainRect();
  const Game& g = data[mainIdx].game;
  if (!data[mainIdx].loaded || !g.valid) return;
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
  const Fav& f = gFavs->items[mainIdx];
  const FavData& d = data[mainIdx];
  const Game& g = d.game;
  int cx = m.x + m.w / 2;

  tft.fillRoundRect(m.x, m.y, m.w, m.h, 10, col::card);
  tft.fillRect(m.x + 12, m.y, m.w - 24, 5, d.loaded ? d.color : col::panelHi);
  drawGear(tft);
  memo = MainMemo();

  if (!d.loaded) {
    // Centred in the card (not the screen), wrapped to fit it.
    String msg = d.message.length() ? d.message : "Loading " + String(f.name) + "...";
    int top = m.y + m.h / 2 - (tft.textWidth(msg, 4) <= m.w - 32 ? 13 : 27);  // 1 or 2 lines
    drawWrapped(tft, msg, cx, top, m.w - 32, 4, 28, 2, col::muted, col::card);
    return;
  }

  if (!g.valid) {
    int lx = cx - BIG / 2, ly = m.y + 50;
    if (isTeam(f)) drawLogo(tft, d.teamLogo, lx, ly, BIG, f.abbr);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(col::text, col::card);
    String name = String(f.name) + (d.record.length() ? " (" + d.record + ")" : "");
    tft.drawString(fitText(tft, name, m.w - 20, 4), cx, ly + BIG + 24, 4);
    tft.setTextColor(col::muted, col::card);
    tft.drawString(fitText(tft, d.message, m.w - 20, 4), cx, ly + BIG + 64, 4);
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
  fx::bigText(tft, g.neutral ? "VS" : "@", cx, ly + BIG / 2, 80, col::muted, 0, TFT_BLACK, 1);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(col::text, col::card);
  int nameW = (m.w - 16) / 2;
  for (int s = 0; s < 2; s++) {
    const Side& side = s ? g.home : g.away;
    String name = side.name;
    if (isTeam(f) && side.id == f.id && d.record.length()) name += " (" + d.record + ")";
    tft.drawString(fitText(tft, name, nameW, 2), (s ? hx : ax) + BIG / 2, ly + BIG + 8, 2);
  }

  // Kickoff + where to watch.
  tft.setTextColor(col::text, col::card);
  tft.drawString(fitText(tft, formatKickoff(g.start, g.timeValid), m.w - 20, 4), cx, m.y + 258, 4);
  String where = g.tv;
  if (g.venue.length()) where += (where.length() ? "  -  " : "") + g.venue;
  tft.setTextColor(col::muted, col::card);
  tft.drawString(fitText(tft, where, m.w - 20, 2), cx, m.y + 288, 2);

  drawMainDynamic(tft, true);
}

// ----------------------------------------------------------- small cards --
String smallStatus(const FavData& d) {
  const Game& g = d.game;
  if (!d.loaded) return "...";
  if (!g.valid) return "No games";
  if (g.state == "in") return "LIVE " + g.away.score + "-" + g.home.score;
  if (g.state == "post") return "F " + g.away.score + "-" + g.home.score;
  if (!g.timeValid) return "TBD";
  if (!timeIsSet()) return "--";
  long rem = secsUntil(g);
  return rem > 0 ? formatCountdownShort(rem) : "Soon";
}

void drawSmallStatus(TFT_eSPI& tft, int slot, bool force) {
  int i = slotIdx[slot];
  String s = smallStatus(data[i]);
  if (!force && s == smallMemo[slot]) return;
  smallMemo[slot] = s;
  Rect r = smallRect(slot);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(data[i].game.state == "in" ? col::live : col::gold, col::card);
  tft.setTextPadding(r.w - 14);
  tft.drawString(s, r.x + r.w / 2 + 2, r.y + 61, 2);
  tft.setTextPadding(0);
}

void drawSmallCard(TFT_eSPI& tft, int slot) {
  int i = slotIdx[slot];
  Rect r = smallRect(slot);
  const Fav& f = gFavs->items[i];
  const FavData& d = data[i];
  uint16_t teamC = d.loaded ? fx::vivid(d.color, col::accent) : col::panelHi;

  tft.fillRoundRect(r.x, r.y, r.w, r.h, 8, col::card);
  tft.fillRect(r.x, r.y + 10, 4, r.h - 20, teamC);

  // Name in stadium type, right of the logo (or on its own for playoffs).
  int nameX0 = isTeam(f) ? r.x + 52 : r.x + 8;
  int nameCx = (nameX0 + r.x + r.w - 4) / 2;
  if (isTeam(f)) drawLogo(tft, d.teamLogo, r.x + 8, r.y + 4, SMALL, f.abbr);
  const char* name = f.kind == FavKind::Cfp ? "CFP" : f.kind == FavKind::NflPlayoffs ? "NFL PO" : f.abbr;
  fx::bigText(tft, name, nameCx, r.y + 19, r.x + r.w - 4 - nameX0, TFT_WHITE, 2, teamC, 2);

  if (d.loaded && d.game.valid) {
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(col::muted, col::card);
    tft.drawString(fitText(tft, opponentLine(f, d.game), r.x + r.w - 4 - nameX0, 2), nameCx,
                   r.y + 41, 2);
  }
  tft.drawFastHLine(r.x + 10, r.y + 50, r.w - 20, col::panel);
  drawSmallStatus(tft, slot, true);
}

// -------------------------------------------------------------- refresh --
void drawAll(TFT_eSPI& tft) {
  leds::off();  // no game on: stand and field glow faintly
  mainIdx = pickMain();
  slotCount = 0;
  for (int i = 0; i < gFavs->count; i++) {
    if (i != mainIdx) slotIdx[slotCount++] = i;
  }
  tft.fillScreen(col::bg);
  drawMainCard(tft);
  for (int s = 0; s < slotCount; s++) drawSmallCard(tft, s);
}

void ensureLogos(int i) {
  const FavData& d = data[i];
  if (d.teamLogo.length()) {
    ensureLogo(d.teamLogo, SMALL);
    ensureLogo(d.teamLogo, BIG);
  }
  if (d.game.valid) {
    ensureLogo(d.game.away.logo, BIG);
    ensureLogo(d.game.home.logo, BIG);
  }
}

void scheduleNext(int i, bool ok) {
  const Game& g = data[i].game;
  uint32_t wait;
  if (!ok) wait = data[i].loaded ? 60 * 1000 : 20 * 1000;  // nothing on screen yet: retry sooner
  else if (g.valid && g.state == "in") wait = 60 * 1000;  // live view polls its own game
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

}  // namespace

// The favourite whose game should take over the screen: the first (highest
// priority) one that's live and hasn't already had its final shown.
int liveFav() {
  for (int i = 0; i < gFavs->count; i++) {
    const Game& g = data[i].game;
    if (g.valid && g.state == "in" && g.eventId.length() && !live::finished(g.eventId)) return i;
  }
  return -1;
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

// The favourite whose kickoff is within the game-day window (3 h), or -1.
int pregameFav() {
  if (!timeIsSet()) return -1;
  for (int i = 0; i < gFavs->count; i++) {
    const Game& g = data[i].game;
    if (!g.valid || g.state != "pre" || !g.timeValid || g.eventId.isEmpty()) continue;
    long rem = secsUntil(g);
    // Stays up past the scheduled time until ESPN says the game has started.
    if (rem <= pregame::WINDOW_SECS && rem > -45 * 60) return i;
  }
  return -1;
}

void dashboardBegin(TFT_eSPI& tft, const Favs& favs) {
  gFavs = &favs;
  pinned = -1;
  live::stop();
  pregame::stop();
  for (int i = 0; i < favs.count; i++) {
    data[i] = FavData();
    showLoading(tft, loadingPhrase(favs.items[i], i), "Getting the next game");
    refresh(i);
    lastSig[i] = signature(data[i]);
  }
  ota::markGood();  // schedules loaded: a freshly installed update works
  // Go straight to the right screen, without flashing the dashboard first:
  // a live favourite -> the live view (its loading screen, then the game),
  // kickoff soon -> the game-day screen (drawn on the first loop pass).
  int li = liveFav();
  if (li >= 0) {
    live::begin(*gFavs, data[li].game);
    live::redraw(tft);
  } else if (pregameSnoozed || pregameFav() < 0) {
    drawAll(tft);
  }
}

bool dashboardQuiet() {
  return gFavs && !live::active() && liveFav() < 0 && pregameFav() < 0;
}

void dashboardResume(TFT_eSPI& tft) {
  pregame::stop();  // the game-day screen redraws itself on the next pass
  if (live::active()) live::redraw(tft);
  else if (pregameSnoozed || pregameFav() < 0) drawAll(tft);
}

DashAction dashboardLoop(TFT_eSPI& tft) {
  int scene;
  if (consoleTakeDemo(scene)) {
    runPreviewScene(tft, scene);
    pregame::stop();  // redrawn on the next pass if it's still game time
    if (live::active()) live::redraw(tft);
    else drawAll(tft);
    return DashAction::None;
  }

  // Keep every favourite's next game up to date (one fetch per pass).
  bool changed = false;
  for (int i = 0; i < gFavs->count; i++) {
    if ((int32_t)(millis() - data[i].nextFetchMs) >= 0) {
      refresh(i);
      String sig = signature(data[i]);
      changed = sig != lastSig[i];
      lastSig[i] = sig;
      break;
    }
  }

  // A favourite is playing: the live view takes over the whole screen.
  int li = liveFav();
  if (li >= 0 && !live::following(data[li].game.eventId)) live::begin(*gFavs, data[li].game);
  if (live::active()) {
    pregame::stop();
    live::Result r = live::tick(tft);
    if (r == live::Result::OpenSettings) return DashAction::OpenSettings;
    if (r == live::Result::Ended) {
      for (int i = 0; i < gFavs->count; i++) data[i].nextFetchMs = millis();  // pick up next games
      drawAll(tft);
    }
    return DashAction::None;
  }

  // Kickoff within the hour: the game-day screen takes over.
  if (pregameSnoozed && millis() - pregameSnoozedAt >= PIN_MS) pregameSnoozed = false;
  int pg = pregameSnoozed ? -1 : pregameFav();
  if (pg >= 0) {
    if (!pregame::showing(data[pg].game.eventId)) pregame::begin(tft, *gFavs, data[pg]);
    pregame::Tap t = pregame::tick(tft);
    if (t == pregame::Tap::Settings) return DashAction::OpenSettings;
    if (t == pregame::Tap::Other) {  // peek at the dashboard for a couple of minutes
      pregameSnoozed = true;
      pregameSnoozedAt = millis();
      pregame::stop();
      drawAll(tft);
    }
    return DashAction::None;
  }
  if (pregame::active()) {
    pregame::stop();
    drawAll(tft);
    return DashAction::None;
  }

  // Touch
  TouchPoint p;
  if (touchTapped(p)) {
    if (gearTap().contains(p.x, p.y)) return DashAction::OpenSettings;
    for (int s = 0; s < slotCount; s++) {
      if (smallRect(s).contains(p.x, p.y)) {
        pinned = slotIdx[s];
        pinnedAt = millis();
        drawAll(tft);
        return DashAction::None;
      }
    }
    if (pinned >= 0 && mainRect().contains(p.x, p.y)) {
      pinned = -1;
      drawAll(tft);
      return DashAction::None;
    }
  }

  if (changed || pickMain() != mainIdx) {
    drawAll(tft);
  } else if (millis() - lastTick >= 250) {
    lastTick = millis();
    drawMainDynamic(tft, false);
    for (int s = 0; s < slotCount; s++) drawSmallStatus(tft, s, false);
  }
  return DashAction::None;
}
