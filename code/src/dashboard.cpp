#include "dashboard.h"

#include "espn.h"
#include "logos.h"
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
  int cx = r.x + 22, cy = r.y + 20;
  for (int k = 0; k < 8; k++) {
    float a = k * PI / 4;
    tft.fillCircle(cx + cos(a) * 8, cy + sin(a) * 8, 3, col::muted);
  }
  tft.fillCircle(cx, cy, 7, col::muted);
  tft.fillCircle(cx, cy, 3, col::card);
}

// "@ BUF" / "vs BUF" from our team's point of view.
String opponentLine(const Fav& f, const Game& g) {
  if (!isTeam(f)) return g.away.abbr + (g.neutral ? " v " : " @ ") + g.home.abbr;
  bool weAreHome = g.home.id == f.id;
  const Side& opp = weAreHome ? g.away : g.home;
  return String(weAreHome || g.neutral ? "vs " : "@ ") + opp.abbr;
}

String sideLabel(const Side& s, const Fav& f, const FavData& d) {
  String t = s.rank ? "#" + String(s.rank) + " " + s.name : s.name;
  if (isTeam(f) && s.id == f.id && d.record.length()) t += " (" + d.record + ")";
  return t;
}

// ------------------------------------------------------------ main card --
// Dynamic area of the main card: countdown, or live/final score.
void drawMainDynamic(TFT_eSPI& tft, bool force) {
  Rect m = mainRect();
  const Game& g = data[mainIdx].game;
  if (!data[mainIdx].loaded || !g.valid) return;
  int cx = m.x + m.w / 2;
  int top = m.y + 150, digitsY = m.y + 176, labelY = m.y + 212;

  long rem = secsUntil(g);
  int mode;  // 0 = d/h/m/s, 1 = ddd/h/m, 2 = message, 3 = score
  if (g.state == "in" || g.state == "post") mode = 3;
  else if (!timeIsSet() || !g.timeValid || rem <= 0) mode = 2;
  else mode = rem >= 100L * 86400 ? 1 : 0;

  if (force || mode != memo.mode) {
    tft.fillRect(m.x + 4, top, m.w - 8, 86, col::card);
    memo = MainMemo();
    memo.mode = mode;
  }

  if (mode == 0 || mode == 1) {
    long v[4] = {rem / 86400, rem % 86400 / 3600, rem % 3600 / 60, rem % 60};
    const char* labels[4] = {"DAYS", "HRS", "MIN", "SEC"};
    int n = mode == 0 ? 4 : 3;
    int digitW = tft.textWidth("0", 7);
    int spacing = mode == 0 ? 80 : 104;
    for (int i = 0; i < n; i++) {
      int bx = cx + (int)((i - (n - 1) / 2.0f) * spacing);
      if (v[i] != memo.vals[i]) {
        char buf[6];
        snprintf(buf, sizeof(buf), (i == 0 && mode == 1) ? "%03ld" : "%02ld", v[i]);
        tft.setTextDatum(MC_DATUM);
        tft.setTextColor(col::text, col::card);
        tft.setTextPadding(digitW * strlen(buf));
        tft.drawString(buf, bx, digitsY, 7);
        tft.setTextPadding(0);
        if (memo.vals[i] < 0) {
          tft.setTextColor(col::muted, col::card);
          tft.drawString(labels[i], bx, labelY, 2);
        }
        memo.vals[i] = v[i];
      }
    }
  } else if (mode == 2 && memo.vals[0] < 0) {
    const char* msg = !timeIsSet()       ? "Syncing clock..."
                      : !g.timeValid     ? "Kickoff time TBD"
                                         : "Kickoff soon!";
    drawCentered(tft, msg, top + 40, 4, col::accent, col::card);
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
    drawCentered(tft, d.message.length() ? d.message : "Loading " + String(f.name) + "...",
                 m.y + m.h / 2, 4, col::muted, col::card);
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
    tft.drawString(d.message, cx, ly + BIG + 64, 4);
    return;
  }

  // Event label: "Week 15", "CFP First Round", bowl name...
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(col::muted, col::card);
  String label = g.label;
  label.toUpperCase();
  tft.drawString(fitText(tft, label, m.w - 100, 2), cx, m.y + 20, 2);

  // Away @ home, logos either side.
  int ly = m.y + 36;
  int ax = m.x + 24, hx = m.x + m.w - 24 - BIG;
  drawLogo(tft, g.away.logo, ax, ly, BIG, g.away.abbr);
  drawLogo(tft, g.home.logo, hx, ly, BIG, g.home.abbr);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(col::muted, col::card);
  tft.drawString(g.neutral ? "vs" : "@", cx, ly + BIG / 2, 4);
  tft.setTextColor(col::text, col::card);
  int nameW = (m.w - 16) / 2;
  tft.drawString(fitText(tft, sideLabel(g.away, f, d), nameW, 2), ax + BIG / 2, ly + BIG + 10, 2);
  tft.drawString(fitText(tft, sideLabel(g.home, f, d), nameW, 2), hx + BIG / 2, ly + BIG + 10, 2);

  // Kickoff + where to watch.
  tft.setTextColor(col::text, col::card);
  tft.drawString(fitText(tft, formatKickoff(g.start, g.timeValid), m.w - 20, 4), cx, m.y + 254, 4);
  String where = g.tv;
  if (g.venue.length()) where += (where.length() ? "  -  " : "") + g.venue;
  tft.setTextColor(col::muted, col::card);
  tft.drawString(fitText(tft, where, m.w - 20, 2), cx, m.y + 286, 2);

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
  tft.setTextColor(data[i].game.state == "in" ? col::live : col::text, col::card);
  tft.setTextPadding(r.w - 12);
  tft.drawString(s, r.x + r.w / 2 + 2, r.y + 59, 2);
  tft.setTextPadding(0);
}

void drawSmallCard(TFT_eSPI& tft, int slot) {
  int i = slotIdx[slot];
  Rect r = smallRect(slot);
  const Fav& f = gFavs->items[i];
  const FavData& d = data[i];

  tft.fillRoundRect(r.x, r.y, r.w, r.h, 8, col::card);
  tft.fillRect(r.x, r.y + 10, 4, r.h - 20, d.loaded ? d.color : col::panelHi);

  int tx = r.x + 54;
  tft.setTextDatum(TL_DATUM);
  if (isTeam(f)) {
    drawLogo(tft, d.teamLogo, r.x + 8, r.y + 4, SMALL, f.abbr);
    tft.setTextColor(col::text, col::card);
    tft.drawString(f.abbr, tx, r.y + 6, 4);
  } else {
    tft.setTextColor(d.loaded ? d.color : col::text, col::card);
    tft.drawString(f.kind == FavKind::Cfp ? "CFP" : "NFL", r.x + 10, r.y + 6, 4);
    tx = r.x + 66;
    tft.setTextColor(col::muted, col::card);
    tft.drawString(f.kind == FavKind::Cfp ? "" : "PO", tx, r.y + 12, 2);
  }
  if (d.loaded && d.game.valid) {
    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(col::muted, col::card);
    int y = isTeam(f) ? r.y + 32 : r.y + 32;
    int x = isTeam(f) ? tx : r.x + 10;
    tft.drawString(fitText(tft, opponentLine(f, d.game), r.x + r.w - x - 4, 2), x, y, 2);
  }
  drawSmallStatus(tft, slot, true);
}

// -------------------------------------------------------------- refresh --
void drawAll(TFT_eSPI& tft) {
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
  if (!ok) wait = 60 * 1000;
  else if (g.valid && g.state == "in") wait = 30 * 1000;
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

void dashboardBegin(TFT_eSPI& tft, const Favs& favs) {
  gFavs = &favs;
  pinned = -1;
  for (int i = 0; i < favs.count; i++) {
    data[i] = FavData();
    showLoading(tft, "Loading " + String(favs.items[i].name) + "...");
    refresh(i);
    lastSig[i] = signature(data[i]);
  }
  drawAll(tft);
}

DashAction dashboardLoop(TFT_eSPI& tft) {
  // Touch
  TouchPoint p;
  if (touchTapped(p)) {
    if (gearRect().contains(p.x, p.y)) return DashAction::OpenSettings;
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

  // One due refresh per pass so taps stay responsive.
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
  if (changed || pickMain() != mainIdx) {
    drawAll(tft);
  } else if (millis() - lastTick >= 250) {
    lastTick = millis();
    drawMainDynamic(tft, false);
    for (int s = 0; s < slotCount; s++) drawSmallStatus(tft, s, false);
  }
  return DashAction::None;
}
