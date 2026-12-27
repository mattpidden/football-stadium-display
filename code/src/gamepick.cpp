#include "gamepick.h"

#include <vector>

#include "dashboard.h"
#include "espn.h"
#include "net.h"
#include "picks.h"
#include "time_util.h"
#include "touch.h"
#include "ui.h"

namespace gamepick {
namespace {

constexpr long GAME_SECS = 3 * 3600 + 30 * 60;  // a game is on for about 3.5 hours
constexpr int DAYS_AHEAD = 6;

TouchPoint waitTap() {
  TouchPoint p;
  while (!touchTapped(p)) delay(10);
  return p;
}

bool overlaps(const Game& a, const Game& b) {
  if (!a.start || !b.start) return false;
  long d = (long)(a.start - b.start);
  return d < GAME_SECS && d > -GAME_SECS;
}

String matchup(const Game& g) { return g.away.abbr + (g.neutral ? " vs " : " @ ") + g.home.abbr; }

// "7:30 PM" from "Today, 7:30 PM".
String timeOnly(const Game& g) {
  String k = formatKickoff(g.start, g.timeValid);
  int c = k.lastIndexOf(", ");
  return c >= 0 ? k.substring(c + 2) : k;
}

String rowStatus(const Game& g) {
  if (g.state == "in") return "LIVE " + g.away.score + "-" + g.home.score;
  return g.timeValid ? timeOnly(g) : String("TBD");
}

// Two big choices. Returns 0 (a), 1 (b) or -1 (Cancel).
int askWhich(TFT_eSPI& tft, const String& body, const String& a, const String& b) {
  const Rect bA{20, 196, 212, 70}, bB{248, 196, 212, 70};
  tft.fillScreen(col::bg);
  drawHeader(tft, "Schedule clash", "Cancel");
  drawWrapped(tft, body, SCREEN_W / 2, 64, SCREEN_W - 40, 2, 20, 5, col::text, col::bg);
  drawCentered(tft, "When both are on, show:", 176, 2, col::gold, col::bg);
  drawButton(tft, bA, fitText(tft, a, bA.w - 16, 4).c_str(), col::panelHi, col::text, 4);
  drawButton(tft, bB, fitText(tft, b, bB.w - 16, 4).c_str(), col::accent, col::text, 4);
  drawWrapped(tft, "The other game still shows whenever this one isn't on.", SCREEN_W / 2, 282,
              SCREEN_W - 40, 2, 18, 2, col::muted, col::bg);
  for (;;) {
    TouchPoint p = waitTap();
    if (BACK_TAP.contains(p.x, p.y)) return -1;
    if (bA.contains(p.x, p.y)) return 0;
    if (bB.contains(p.x, p.y)) return 1;
  }
}

// Works out where a new pick goes. False if the person cancelled.
bool choosePriority(TFT_eSPI& tft, const Game& g, bool& above, int& at) {
  auto& list = picks::all();
  above = false;
  at = list.size();
  for (const FavGame& f : dashboardFavGames()) {
    if (f.game.state == "post" || !overlaps(f.game, g)) continue;
    String body = matchup(g) + " overlaps " + f.name + "'s game (" + matchup(f.game) + ", " +
                  formatKickoff(f.game.start, f.game.timeValid) + ").";
    int c = askWhich(tft, body, f.name, matchup(g));
    if (c < 0) return false;
    above = c == 1;
    break;  // one answer puts it above or below all favourites
  }
  for (size_t j = 0; j < list.size(); j++) {
    const picks::Entry& e = list[j];
    if (e.aboveFavs != above) continue;  // already decided by the favourites answer
    Game other = e.game;
    if (!e.loaded) other.start = e.start;
    if (!overlaps(other, g)) continue;
    String body = matchup(g) + " overlaps " + e.matchup() + ", which you've already picked (" +
                  formatKickoff(e.start, true) + ").";
    int c = askWhich(tft, body, e.matchup(), matchup(g));
    if (c < 0) return false;
    if (c == 1) {
      at = j;  // ahead of that one
      break;
    }
  }
  return true;
}

String dayKey(int off) {
  time_t t = time(nullptr) + off * 86400L;
  struct tm k;
  localtime_r(&t, &k);
  char buf[12];
  strftime(buf, sizeof buf, "%Y%m%d", &k);
  return buf;
}

String dayLabel(int off) {
  if (off == 0) return "Today";
  if (off == 1) return "Tomorrow";
  time_t t = time(nullptr) + off * 86400L;
  struct tm k;
  localtime_r(&t, &k);
  char buf[16];
  strftime(buf, sizeof buf, "%a %b %e", &k);
  return buf;
}

// Whose game this is, if it's one a favourite already shows.
String favOwner(const Game& g) {
  for (const FavGame& f : dashboardFavGames()) {
    if (f.game.eventId == g.eventId) return f.name;
  }
  return "";
}

// ---- the schedule, loaded in bulk ----
// Both leagues for 3 days at a time, so switching tab or day is instant.
// Kept while "My games" is open, and reloaded after a few minutes.
constexpr int CHUNK = 3;
constexpr uint32_t FRESH_MS = 5 * 60 * 1000;
constexpr uint32_t MIN_BLOCK = 50000;  // keep room for the next download

struct DayList {
  bool loaded = false, ok = false;
  uint32_t atMs = 0;
  std::vector<Game> games;
};
DayList gDays[2][DAYS_AHEAD + 1];  // [nfl][day]
String gDay0;                      // today's date when gDays was filled

const char* leagueOf(int nfl) { return nfl ? "nfl" : "college-football"; }

bool needsLoad(const DayList& d) { return !d.loaded || millis() - d.atMs > FRESH_MS; }

void freeDay(DayList& d) {
  d = DayList();
  d.games.shrink_to_fit();
}

void clearCache() {
  for (auto& lg : gDays)
    for (DayList& d : lg) freeDay(d);
  gDay0 = "";
}

void loadingBar(TFT_eSPI& tft, int done, int total) {
  const int x = 90, y = 232, w = 300, h = 12;
  tft.fillRoundRect(x, y, w, h, 6, col::panel);
  int fw = total ? w * done / total : 0;
  if (fw > 0) tft.fillRoundRect(x, y, max(fw, h), h, 6, col::accent);
}

void fetchDay(int nfl, int day) {
  DayList& d = gDays[nfl][day];
  d.ok = fetchDayGames(leagueOf(nfl), dayKey(day), d.games);
  d.loaded = true;
  d.atMs = millis();
  if (!d.ok) d.games.clear();
}

// Makes sure both leagues are loaded for the 3-day block holding `day`.
void ensureBlock(TFT_eSPI& tft, int day) {
  NetForeground fg;
  if (gDay0 != dayKey(0)) {  // past midnight: day numbers have moved
    clearCache();
    gDay0 = dayKey(0);
  }
  int from = day / CHUNK * CHUNK, to = min(from + CHUNK - 1, DAYS_AHEAD);
  int todo = 0;
  for (int n = 0; n < 2; n++)
    for (int d = from; d <= to; d++) todo += needsLoad(gDays[n][d]);
  if (!todo) return;
  if (ESP.getMaxAllocHeap() < MIN_BLOCK) {  // short on memory: drop the other days
    for (int n = 0; n < 2; n++)
      for (int d = 0; d <= DAYS_AHEAD; d++)
        if (d < from || d > to) freeDay(gDays[n][d]);
  }
  String range = from == to ? dayLabel(from) : dayLabel(from) + " to " + dayLabel(to);
  showLoading(tft, "Reading the TV listings", "College and NFL, " + range);
  int done = 0;
  loadingBar(tft, 0, todo);
  for (int d = from; d <= to; d++) {
    for (int n = 0; n < 2; n++) {
      if (!needsLoad(gDays[n][d])) continue;
      fetchDay(n, d);
      loadingBar(tft, ++done, todo);
    }
  }
  Serial.printf("[games] days %d-%d loaded, heap %u, max block %u\n", from, to, ESP.getFreeHeap(),
                ESP.getMaxAllocHeap());
}

void runAddGames(TFT_eSPI& tft) {
  constexpr int ROWS = 5, ROW_Y = 94, ROW_H = 38;
  const Rect tabC{8, 50, 112, 36}, tabN{124, 50, 76, 36};
  const Rect bPrevDay{212, 50, 44, 36}, bNextDay{428, 50, 44, 36};
  const Rect bPrev{8, 286, 96, 30}, bNext{376, 286, 96, 30};
  const Rect listArea{8, ROW_Y, 464, ROWS * ROW_H};
  auto rowRect = [](int i) { return Rect{8, (int16_t)(ROW_Y + i * ROW_H), 464, ROW_H - 4}; };

  static bool nfl = false;  // remembers the last league
  int day = 0, page = 0;

  for (;;) {
    ensureBlock(tft, day);  // instant unless this block isn't loaded yet (or is old)
    DayList& dl = gDays[nfl][day];
    const std::vector<Game>& games = dl.games;
    bool failed = !dl.ok;
    if (page * ROWS >= (int)games.size()) page = 0;
    int pages = max<int>(1, (games.size() + ROWS - 1) / ROWS);

    auto& list = picks::all();
    tft.fillScreen(col::bg);
    String title = "Add games (" + String(list.size()) + " of " + String(picks::MAX_PICKS) + ")";
    drawHeader(tft, title.c_str(), "Done");
    drawButton(tft, tabC, "College", nfl ? col::panel : col::accent, col::text, 4);
    drawButton(tft, tabN, "NFL", nfl ? col::accent : col::panel, col::text, 4);
    if (day > 0) drawButton(tft, bPrevDay, "<", col::panelHi, col::text, 4);
    if (day < DAYS_AHEAD) drawButton(tft, bNextDay, ">", col::panelHi, col::text, 4);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(col::text, col::bg);
    tft.drawString(dayLabel(day), 342, 69, 4);

    if (failed) {
      drawCentered(tft, "Can't reach ESPN", 170, 4, col::danger, col::bg);
      drawCentered(tft, "Tap here to try again.", 200, 2, col::muted, col::bg);
    } else if (games.empty()) {
      drawCentered(tft, "No games left to play this day", 170, 4, col::muted, col::bg);
    }
    for (int i = 0; i < ROWS; i++) {
      size_t idx = page * ROWS + i;
      if (idx >= games.size()) break;
      const Game& g = games[idx];
      Rect r = rowRect(i);
      bool picked = picks::contains(g.eventId);
      String owner = favOwner(g);
      uint16_t fill = picked ? col::panelHi : col::panel;
      tft.fillRoundRect(r.x, r.y, r.w, r.h, 6, fill);
      // Tick box (or a star for a favourite's game, already shown).
      int bx = r.x + 10, by = r.y + (r.h - 20) / 2;
      if (owner.length()) {
        tft.fillRoundRect(bx, by, 20, 20, 4, col::gold);
      } else {
        tft.drawRoundRect(bx, by, 20, 20, 4, picked ? col::accent : col::muted);
        if (picked) tft.fillRoundRect(bx + 4, by + 4, 12, 12, 2, col::accent);
      }
      tft.setTextDatum(ML_DATUM);
      tft.setTextColor(col::text, fill);
      String m = matchup(g);
      tft.drawString(m, r.x + 40, r.y + r.h / 2 + 1, 4);
      int after = r.x + 40 + tft.textWidth(m, 4) + 10;
      String status = rowStatus(g);
      tft.setTextDatum(MR_DATUM);
      tft.setTextColor(g.state == "in" ? col::live : col::gold, fill);
      tft.drawString(status, r.x + r.w - 10, r.y + r.h / 2 + 1, 2);
      int statusX = r.x + r.w - 10 - tft.textWidth(status, 2) - 10;
      String note = owner.length() ? owner + "'s game" : g.label.length() ? g.label : g.tv;
      if (statusX - after > 30 && note.length()) {
        tft.setTextDatum(ML_DATUM);
        tft.setTextColor(owner.length() ? col::gold : col::muted, fill);
        tft.drawString(fitText(tft, note, statusX - after, 2), after, r.y + r.h / 2 + 1, 2);
      }
    }
    if (pages > 1) {
      if (page > 0) drawButton(tft, bPrev, "Prev", col::panelHi);
      if (page < pages - 1) drawButton(tft, bNext, "Next", col::panelHi);
      drawCentered(tft, "Page " + String(page + 1) + " of " + String(pages), 301, 2, col::muted, col::bg);
    }

    TouchPoint p = waitTap();
    if (BACK_TAP.contains(p.x, p.y)) return;
    if (tabC.contains(p.x, p.y) && nfl) { nfl = false; page = 0; continue; }
    if (tabN.contains(p.x, p.y) && !nfl) { nfl = true; page = 0; continue; }
    if (day > 0 && bPrevDay.contains(p.x, p.y)) { day--; page = 0; continue; }
    if (day < DAYS_AHEAD && bNextDay.contains(p.x, p.y)) { day++; page = 0; continue; }
    if (failed && listArea.contains(p.x, p.y)) {
      showLoading(tft, "Reading the TV listings",
                  (nfl ? "NFL games, " : "College games, ") + dayLabel(day));
      NetForeground fg;
      fetchDay(nfl, day);
      continue;
    }
    if (pages > 1 && page > 0 && bPrev.contains(p.x, p.y)) { page--; continue; }
    if (pages > 1 && page < pages - 1 && bNext.contains(p.x, p.y)) { page++; continue; }
    for (int i = 0; i < ROWS; i++) {
      size_t idx = page * ROWS + i;
      if (idx >= games.size() || !rowRect(i).contains(p.x, p.y)) continue;
      const Game& g = games[idx];
      String owner = favOwner(g);
      int at = picks::indexOf(g.eventId);
      if (owner.length()) {
        showMessage(tft, "Already on your display", "This is " + owner + "'s game, so it shows anyway.",
                    col::gold);
      } else if (at >= 0) {
        picks::remove(at);  // tap again to unpick
      } else if ((int)list.size() >= picks::MAX_PICKS) {
        showMessage(tft, "That's the limit",
                    "You can pick up to " + String(picks::MAX_PICKS) + " games. Remove one first.",
                    col::gold);
      } else {
        bool above;
        int pos;
        if (choosePriority(tft, g, above, pos)) picks::add(g, above, pos);
      }
      break;
    }
  }
}

String pickStatus(const picks::Entry& e) {
  if (e.loaded && e.game.state == "in") return "LIVE " + e.game.away.score + "-" + e.game.home.score;
  if (e.loaded && e.game.state == "post") return "Final";
  return formatKickoff(e.start, !e.loaded || e.game.timeValid);
}

}  // namespace

void runMyGames(TFT_eSPI& tft) {
  struct FreeOnExit {
    ~FreeOnExit() { clearCache(); }  // the schedule's memory goes back to the dashboard
  } freeOnExit;
  const Rect bAdd{330, 5, 144, 34};
  auto rowRect = [](int i) { return Rect{8, (int16_t)(52 + i * 44), 464, 40}; };
  for (;;) {
    auto& list = picks::all();
    tft.fillScreen(col::bg);
    drawHeader(tft, "My games", "Back");
    bool full = (int)list.size() >= picks::MAX_PICKS;
    if (!full) drawButton(tft, bAdd, "+ Add games", col::accent, col::text, 4);
    if (list.empty()) {
      drawCentered(tft, "No games picked yet", 130, 4, col::text, col::bg);
      drawWrapped(tft,
                  "Pick any NFL or college game and the display shows it live, just like one of "
                  "your teams. It's removed by itself once it's over.",
                  SCREEN_W / 2, 162, SCREEN_W - 80, 2, 20, 4, col::muted, col::bg);
    }
    for (size_t i = 0; i < list.size(); i++) {
      const picks::Entry& e = list[i];
      Rect r = rowRect(i);
      tft.fillRoundRect(r.x, r.y, r.w, r.h, 6, col::panel);
      tft.setTextDatum(ML_DATUM);
      tft.setTextColor(col::text, col::panel);
      tft.drawString(e.matchup(), r.x + 12, r.y + r.h / 2 + 1, 4);
      bool live = e.loaded && e.game.state == "in";
      tft.setTextDatum(MR_DATUM);
      tft.setTextColor(live ? col::live : col::muted, col::panel);
      int sx = r.x + r.w - 104;
      tft.drawString(fitText(tft, pickStatus(e), 170, 2), sx, r.y + (e.aboveFavs ? 12 : 21), 2);
      if (e.aboveFavs) {
        tft.setTextColor(col::gold, col::panel);
        tft.drawString("ahead of favourites", sx, r.y + 29, 2);
      }
      Rect rm{(int16_t)(r.x + r.w - 94), (int16_t)(r.y + 4), 88, 32};
      drawButton(tft, rm, "Remove", col::danger, col::text, 2);
    }

    TouchPoint p = waitTap();
    if (BACK_TAP.contains(p.x, p.y)) return;
    if (!full && bAdd.contains(p.x, p.y)) {
      runAddGames(tft);
      continue;
    }
    for (size_t i = 0; i < list.size(); i++) {
      Rect r = rowRect(i);
      Rect rmTap{(int16_t)(r.x + r.w - 110), r.y, 110, r.h};  // generous: resistive touch
      if (rmTap.contains(p.x, p.y)) {
        picks::remove(i);
        break;
      }
    }
  }
}

}  // namespace gamepick
