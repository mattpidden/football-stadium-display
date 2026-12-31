#include "gamepick.h"

#include <vector>

#include "dashboard.h"
#include "espn.h"
#include "net.h"
#include "picks.h"
#include "time_util.h"
#include "touch.h"
#include "ui.h"
#include "watchdog.h"

namespace gamepick {
namespace {

constexpr long GAME_SECS = 3 * 3600 + 30 * 60;  // a game is on for about 3.5 hours
constexpr int DAYS = 3;  // today and the next two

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
    String body = matchup(g) + " overlaps the " + f.name + " game (" + matchup(f.game) + ", " +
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

String dayLabel(int off) {  // "Today", "Fri"
  if (off == 0) return "Today";
  time_t t = time(nullptr) + off * 86400L;
  struct tm k;
  localtime_r(&t, &k);
  char buf[16];
  strftime(buf, sizeof buf, "%a", &k);
  return buf;
}

// Whose game this is, if it's one a favourite already shows.
String favOwner(const Game& g) {
  for (const FavGame& f : dashboardFavGames()) {
    if (f.game.eventId == g.eventId) return f.name;
  }
  return "";
}

// ---- the schedule ----
// Today is loaded first and shown straight away. The other days load behind it
// in a task of their own, so the screen keeps responding meanwhile.
//
// Who may touch what: the loader only ever fills in a list that isn't loaded,
// and only this screen empties one, so the screen can read a loaded list
// freely. Everything else here is used under the lock.
constexpr uint32_t FRESH_MS = 5 * 60 * 1000;

struct DayList {
  bool loaded = false, ok = false;
  uint32_t atMs = 0;
  std::vector<Game> games;
};
DayList gDays[2][DAYS];       // [nfl][day]
String gDay0;                 // today's date when gDays was filled
bool gOpen = false;           // the screen is up: keep loading
bool gLoading = false;        // the loader task is running
uint32_t gRound = 0;          // goes up when gDays is emptied: older downloads are dropped
int gWantNfl = 0, gWantDay = 0;  // what's on screen: loaded first

struct Locked {
  Locked() { xSemaphoreTake(lock(), portMAX_DELAY); }
  ~Locked() { xSemaphoreGive(lock()); }
  static SemaphoreHandle_t lock() {
    static SemaphoreHandle_t l = xSemaphoreCreateMutex();
    return l;
  }
};

const char* leagueOf(int nfl) { return nfl ? "nfl" : "college-football"; }

// Call with the lock held.
void clearDays() {
  for (auto& lg : gDays)
    for (DayList& d : lg) d = DayList();
  gDay0 = "";
  gRound++;
}

// Downloads one list that's needed: what's on screen first, then that day's
// other league, then the rest in order. False if there's nothing to do.
bool loadNext() {
  int nfl = -1, day = 0;
  uint32_t round;
  String date;
  {
    Locked l;
    if (!gOpen) return false;
    for (int i = -1; i < DAYS && nfl < 0; i++) {
      int d = i < 0 ? gWantDay : i;
      for (int n : {gWantNfl, 1 - gWantNfl}) {
        if (nfl < 0 && !gDays[n][d].loaded) nfl = n, day = d;
      }
    }
    if (nfl < 0) return false;
    round = gRound;
    date = dayKey(day);
  }
  std::vector<Game> games;
  bool ok = fetchDayGames(leagueOf(nfl), date, games);
  Locked l;
  if (round != gRound) return true;  // the screen was closed meanwhile
  DayList& d = gDays[nfl][day];
  d.ok = ok;
  d.games.clear();
  if (ok) d.games.swap(games);
  d.atMs = millis();
  d.loaded = true;
  return true;
}

void loaderTask(void*) {
  {
    NetForeground fg;  // worth a retry, and no spinner: this screen is being drawn on
    for (;;) {
      if (loadNext()) continue;
      Locked l;
      bool todo = false;
      for (auto& lg : gDays)
        for (DayList& d : lg) todo |= !d.loaded;
      if (gOpen && todo) continue;  // something was added just now
      gLoading = false;
      Serial.printf("[games] loader done, heap %u, max block %u, stack spare %u\n", ESP.getFreeHeap(),
                    ESP.getMaxAllocHeap(), (unsigned)uxTaskGetStackHighWaterMark(nullptr));
      break;
    }
  }
  vTaskDelete(nullptr);
}

void loadingBar(TFT_eSPI& tft, int done, int total) {
  const int x = 90, y = 232, w = 300, h = 12;
  tft.fillRoundRect(x, y, w, h, 6, col::panel);
  int fw = total ? w * done / total : 0;
  if (fw > 0) tft.fillRoundRect(x, y, max(fw, h), h, 6, col::accent);
}

bool isLoaded(int nfl, int day) {
  Locked l;
  return gDays[nfl][day].loaded;
}

// Puts this list first in the queue, drops anything out of date, and makes
// sure the loader is running if there's something to load.
void want(int nfl, int day) {
  Locked l;
  if (gDay0 != dayKey(0)) {  // just opened, or past midnight: day numbers have moved
    clearDays();
    gDay0 = dayKey(0);
  }
  gWantNfl = nfl;
  gWantDay = day;
  bool todo = false;
  for (auto& lg : gDays) {
    for (DayList& d : lg) {
      if (d.loaded && millis() - d.atMs > FRESH_MS) d = DayList();
      todo |= !d.loaded;
    }
  }
  if (!todo || gLoading) return;
  // Core 0, next to the Wi-Fi: the screen and the lights run on core 1.
  gLoading = xTaskCreatePinnedToCore(loaderTask, "games", 10240, nullptr, 1, nullptr, 0) == pdPASS;
}

// Waits for a list (or the whole day's two), with a loading screen if it isn't
// here yet.
void waitFor(TFT_eSPI& tft, int nfl, int day, bool both) {
  want(nfl, day);
  auto ready = [&] { return (int)isLoaded(nfl, day) + (both ? (int)isLoaded(!nfl, day) : 0); };
  const int total = both ? 2 : 1;
  int got = ready();
  if (got == total) return;
  String what = both ? "NFL and college" : nfl ? "NFL" : "College";
  showLoading(tft, "Reading the TV listings", what + " games, " + dayLabel(day));
  loadingBar(tft, got, total);
  while (got < total) {
    watchdog::feed();
    bool running;
    {
      Locked l;
      running = gLoading;
    }
    if (running) delay(10);
    else loadNext();  // no memory for the task: load it here instead
    int now = ready();
    if (now != got) loadingBar(tft, got = now, total);
  }
}

// Call with the lock held.
bool inSchedule(const String& eventId) {
  for (auto& lg : gDays)
    for (DayList& d : lg)
      for (const Game& g : d.games)
        if (g.eventId == eventId) return true;
  return false;
}

// Whether a picked game belongs at the top of Today because no day lists it
// (one still going after midnight, or a download that failed), so that it can
// always be unpicked. Call with the lock held.
bool unlisted(const Game& g) {
  if (inSchedule(g.eventId)) return false;
  time_t t = g.start;
  struct tm k;
  localtime_r(&t, &k);
  char date[12];
  strftime(date, sizeof date, "%Y%m%d", &k);
  if (gDay0 >= date) return true;
  for (auto& lg : gDays)  // a later game: its day may just not be loaded yet
    for (DayList& d : lg)
      if (!d.loaded) return false;
  return true;
}

}  // namespace

void run(TFT_eSPI& tft) {
  struct FreeOnExit {
    ~FreeOnExit() {  // the schedule's memory goes back to the dashboard
      Locked l;
      gOpen = false;  // the loader stops after the download it's on
      clearDays();
    }
  } freeOnExit;
  constexpr int ROWS = 5, ROW_Y = 94, ROW_H = 38;
  const Rect tabC{8, 50, 102, 36}, tabN{114, 50, 64, 36};
  auto dayRect = [](int d) { return Rect{(int16_t)(200 + d * 92), 50, 88, 36}; };
  const Rect bPrev{8, 286, 96, 30}, bNext{376, 286, 96, 30};
  const Rect listArea{8, ROW_Y, 464, ROWS * ROW_H};
  auto rowRect = [](int i) { return Rect{8, (int16_t)(ROW_Y + i * ROW_H), 464, ROW_H - 4}; };

  static bool nfl = false;  // remembers the last league
  int day = 0, page = 0;
  {
    Locked l;
    gOpen = true;
  }
  std::vector<Game> pickedBefore;  // copies: unticking one keeps its row
  for (const picks::Entry& e : picks::all()) pickedBefore.push_back(e.view());
  // A loaded day's games in a league, with any unlisted picks first.
  auto listFor = [&](bool n, int d) {
    Locked l;
    std::vector<const Game*> out;
    if (d == 0)
      for (const Game& g : pickedBefore)
        if (g.league == leagueOf(n) && unlisted(g)) out.push_back(&g);
    for (const Game& g : gDays[n][d].games) out.push_back(&g);
    return out;
  };
  // Open on today. If there's nothing on in this league try the other one, and
  // if neither has a game left, the next day.
  auto worthShowing = [&](bool n, int d) { return !gDays[n][d].ok || !listFor(n, d).empty(); };
  bool found = false;
  for (int d = 0; d < DAYS && !found; d++) {
    waitFor(tft, nfl, d, true);
    if (worthShowing(nfl, d)) found = true;
    else if (worthShowing(!nfl, d)) found = true, nfl = !nfl;
    if (found) day = d;
  }

  for (;;) {
    waitFor(tft, nfl, day, false);  // instant if it's loaded
    const std::vector<const Game*> games = listFor(nfl, day);
    bool failed = !gDays[nfl][day].ok;
    if (page * ROWS >= (int)games.size()) page = 0;
    int pages = max<int>(1, (games.size() + ROWS - 1) / ROWS);

    auto& list = picks::all();
    tft.fillScreen(col::bg);
    String title = "Add a game (" + String(list.size()) + " of " + String(picks::MAX_PICKS) + " picked)";
    drawHeader(tft, title.c_str(), "Done");
    drawButton(tft, tabC, "College", nfl ? col::panel : col::accent, col::text, 4);
    drawButton(tft, tabN, "NFL", nfl ? col::accent : col::panel, col::text, 4);
    for (int d = 0; d < DAYS; d++) {
      drawButton(tft, dayRect(d), dayLabel(d).c_str(), d == day ? col::accent : col::panel, col::text, 4);
    }

    if (failed && games.empty()) {
      drawCentered(tft, "Can't reach ESPN", 170, 4, col::danger, col::bg);
      drawCentered(tft, "Tap here to try again.", 200, 2, col::muted, col::bg);
    } else if (games.empty()) {
      drawCentered(tft, "No games left to play this day", 170, 4, col::muted, col::bg);
    }
    for (int i = 0; i < ROWS; i++) {
      size_t idx = page * ROWS + i;
      if (idx >= games.size()) break;
      const Game& g = *games[idx];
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
      bool extra = day == 0 && g.start - time(nullptr) > 86400L;  // an unlisted pick, days away
      String status = extra ? formatKickoff(g.start, g.timeValid) : rowStatus(g);
      tft.setTextDatum(MR_DATUM);
      tft.setTextColor(g.state == "in" ? col::live : col::gold, fill);
      tft.drawString(status, r.x + r.w - 10, r.y + r.h / 2 + 1, 2);
      int statusX = r.x + r.w - 10 - tft.textWidth(status, 2) - 10;
      if (g.state == "pre" && g.odds.line.length()) {  // the spread, in a column of its own
        int right = min(statusX, r.x + r.w - 84);
        int w = tft.textWidth(g.odds.line, 2);
        if (right - w - after > 0) {
          tft.setTextColor(col::text, fill);
          tft.drawString(g.odds.line, right, r.y + r.h / 2 + 1, 2);
          statusX = right - max(w, 66) - 10;
        }
      }
      String note = owner.length() ? owner + " game" : g.label.length() ? g.label : g.tv;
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
    for (int d = 0; d < DAYS; d++) {
      if (dayRect(d).contains(p.x, p.y)) day = d, page = 0;
    }
    if (failed && games.empty() && listArea.contains(p.x, p.y)) {
      Locked l;  // everything that failed is loaded again, this one first
      for (auto& lg : gDays)
        for (DayList& d : lg)
          if (d.loaded && !d.ok) d = DayList();
      continue;
    }
    if (pages > 1 && page > 0 && bPrev.contains(p.x, p.y)) { page--; continue; }
    if (pages > 1 && page < pages - 1 && bNext.contains(p.x, p.y)) { page++; continue; }
    for (int i = 0; i < ROWS; i++) {
      size_t idx = page * ROWS + i;
      if (idx >= games.size() || !rowRect(i).contains(p.x, p.y)) continue;
      const Game& g = *games[idx];
      String owner = favOwner(g);
      int at = picks::indexOf(g.eventId);
      if (owner.length()) {
        showMessage(tft, "Already on your display", "This is the " + owner + " game, so it's already in the line-up.",
                    col::gold);
      } else if (at >= 0) {
        picks::remove(at);  // tap again to unpick
      } else if ((int)list.size() >= picks::MAX_PICKS) {
        showMessage(tft, "That's the limit",
                    "You can pick up to " + String(picks::MAX_PICKS) + " games. Untick one first.",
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

}  // namespace gamepick
