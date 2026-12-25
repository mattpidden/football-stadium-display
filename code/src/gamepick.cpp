#include "gamepick.h"

#include <vector>

#include "dashboard.h"
#include "espn.h"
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

void runAddGames(TFT_eSPI& tft) {
  constexpr int ROWS = 5, ROW_Y = 94, ROW_H = 38;
  const Rect tabC{8, 50, 112, 36}, tabN{124, 50, 76, 36};
  const Rect bPrevDay{212, 50, 44, 36}, bNextDay{428, 50, 44, 36};
  const Rect bPrev{8, 286, 96, 30}, bNext{376, 286, 96, 30};
  auto rowRect = [](int i) { return Rect{8, (int16_t)(ROW_Y + i * ROW_H), 464, ROW_H - 4}; };

  static bool nfl = false;  // remembers the last league
  int day = 0, page = 0;
  std::vector<Game> games;
  bool loaded = false, failed = false;

  for (;;) {
    String league = nfl ? "nfl" : "college-football";
    if (!loaded) {
      showLoading(tft, "Reading the TV listings", (nfl ? "NFL games, " : "College games, ") + dayLabel(day));
      failed = !fetchDayGames(league, dayKey(day), games);
      loaded = true;
      page = 0;
    }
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
      drawCentered(tft, "Tap a tab or a day to try again.", 200, 2, col::muted, col::bg);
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
    if (tabC.contains(p.x, p.y) && (nfl || failed)) { nfl = false; loaded = false; continue; }
    if (tabN.contains(p.x, p.y) && (!nfl || failed)) { nfl = true; loaded = false; continue; }
    if (day > 0 && bPrevDay.contains(p.x, p.y)) { day--; loaded = false; continue; }
    if (day < DAYS_AHEAD && bNextDay.contains(p.x, p.y)) { day++; loaded = false; continue; }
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
