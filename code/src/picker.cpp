#include "picker.h"

#include <vector>

#include "espn.h"
#include "touch.h"
#include "ui.h"

namespace {

std::vector<TeamGroup> nflDivisions;  // fetched once per boot

const Rect bNfl{12, 92, 222, 86};
const Rect bCollege{246, 92, 222, 86};
const Rect bCfp{12, 188, 222, 58};
const Rect bNflPo{246, 188, 222, 58};
const Rect bDone{12, 258, 222, 54};
const Rect bReset{246, 258, 222, 54};

TouchPoint waitTap() {
  TouchPoint p;
  while (!touchTapped(p)) delay(5);
  return p;
}

void drawTitleBar(TFT_eSPI& tft, const String& title) {
  tft.fillScreen(col::bg);
  drawHeader(tft, title.c_str(), "Back");
}

// ------------------------------------------------------------- main menu --
enum class Choice { Nfl, College, Cfp, NflPlayoffs, Done, StartOver, Back };

void drawMenu(TFT_eSPI& tft, const Favs& favs, bool allowBack) {
  tft.fillScreen(col::bg);
  char title[48];
  if (favs.count == 0) snprintf(title, sizeof(title), "Pick your favourite team");
  else snprintf(title, sizeof(title), "Pick favourite #%d", favs.count + 1);
  drawHeader(tft, title, allowBack ? "Back" : nullptr);

  String sub;
  if (favs.count == 0) {
    sub = "Follow up to 5. Your #1 gets the big card.";
  } else {
    sub = "So far: ";
    for (int i = 0; i < favs.count; i++) {
      if (i) sub += ", ";
      sub += favs.items[i].name;
    }
  }
  drawCentered(tft, sub, 68, 2, col::muted, col::bg);

  drawButton(tft, bNfl, "NFL team", col::panelHi, col::text, 4);
  drawButton(tft, bCollege, "College team", col::panelHi, col::text, 4);
  bool hasCfp = favs.contains(FavKind::Cfp, "cfp");
  bool hasNflPo = favs.contains(FavKind::NflPlayoffs, "nflpo");
  drawButton(tft, bCfp, hasCfp ? "CFP (added)" : "College Football Playoff",
             hasCfp ? col::panel : col::panelHi, hasCfp ? col::muted : col::text);
  drawButton(tft, bNflPo, hasNflPo ? "NFL Playoffs (added)" : "NFL Playoffs",
             hasNflPo ? col::panel : col::panelHi, hasNflPo ? col::muted : col::text);
  if (favs.count > 0) {
    drawButton(tft, bDone, "No more, done", col::accent, col::text, 4);
    drawButton(tft, bReset, "Start over", col::panel);
  }
}

Choice waitMenu(const Favs& favs, bool allowBack) {
  for (;;) {
    TouchPoint p = waitTap();
    if (allowBack && BACK_BTN.contains(p.x, p.y)) return Choice::Back;
    if (bNfl.contains(p.x, p.y)) return Choice::Nfl;
    if (bCollege.contains(p.x, p.y)) return Choice::College;
    if (bCfp.contains(p.x, p.y) && !favs.contains(FavKind::Cfp, "cfp")) return Choice::Cfp;
    if (bNflPo.contains(p.x, p.y) && !favs.contains(FavKind::NflPlayoffs, "nflpo"))
      return Choice::NflPlayoffs;
    if (favs.count > 0 && bDone.contains(p.x, p.y)) return Choice::Done;
    if (favs.count > 0 && bReset.contains(p.x, p.y)) return Choice::StartOver;
  }
}

// -------------------------------------------------------------- NFL grid --
// All 32 teams on one screen: a row per division, 4 teams per row.
bool pickNfl(TFT_eSPI& tft, Favs& favs) {
  if (nflDivisions.empty()) {
    showLoading(tft, "Loading NFL teams...");
    if (!fetchNflDivisions(nflDivisions)) {
      showMessage(tft, "Couldn't load teams", "Check your Wi-Fi and try again.", col::danger);
      return false;
    }
  }
  constexpr int Y0 = 46, ROW = 34, LABEL_W = 70;
  constexpr int CELL_W = (SCREEN_W - LABEL_W - 2) / 4;
  auto cell = [](int r, int c) {
    return Rect{(int16_t)(LABEL_W + c * CELL_W), (int16_t)(Y0 + r * ROW), CELL_W - 4, ROW - 4};
  };
  int rows = min((int)nflDivisions.size(), 8);

  drawTitleBar(tft, "Pick an NFL team");
  for (int r = 0; r < rows; r++) {
    const TeamGroup& g = nflDivisions[r];
    tft.setTextDatum(ML_DATUM);
    tft.setTextColor(col::muted, col::bg);
    tft.drawString(fitText(tft, g.name, LABEL_W - 6, 2), 4, Y0 + r * ROW + ROW / 2 - 2, 2);
    for (int c = 0; c < min((int)g.teams.size(), 4); c++) {
      const TeamEntry& t = g.teams[c];
      bool picked = favs.contains(FavKind::NflTeam, t.id.c_str());
      drawButton(tft, cell(r, c), fitText(tft, t.name, CELL_W - 12, 2).c_str(),
                 picked ? col::accent : col::panel);
    }
  }

  for (;;) {
    TouchPoint p = waitTap();
    if (BACK_BTN.contains(p.x, p.y)) return false;
    for (int r = 0; r < rows; r++) {
      const TeamGroup& g = nflDivisions[r];
      for (int c = 0; c < min((int)g.teams.size(), 4); c++) {
        if (!cell(r, c).contains(p.x, p.y)) continue;
        const TeamEntry& t = g.teams[c];
        if (favs.add(FavKind::NflTeam, t.id.c_str(), t.abbr.c_str(), t.name.c_str())) return true;
      }
    }
  }
}

// ---------------------------------------------------------- college grids --
// Returns true if a team was picked, false for Back.
bool pickCollegeTeam(TFT_eSPI& tft, Favs& favs, const char* confName,
                     const std::vector<TeamEntry>& teams) {
  constexpr int COLS = 3, ROWS = 6, PER_PAGE = COLS * ROWS;
  auto cell = [](int i) {
    return Rect{(int16_t)(12 + (i % COLS) * 154), (int16_t)(50 + (i / COLS) * 45), 148, 40};
  };
  const Rect bPrev{SCREEN_W - 124, 6, 56, 32}, bNext{SCREEN_W - 62, 6, 56, 32};
  int pages = (teams.size() + PER_PAGE - 1) / PER_PAGE;
  int page = 0;

  for (;;) {
    drawTitleBar(tft, confName);
    if (pages > 1) {
      drawButton(tft, bPrev, "<", page > 0 ? col::panelHi : col::panel, col::text, 4);
      drawButton(tft, bNext, ">", page < pages - 1 ? col::panelHi : col::panel, col::text, 4);
    }
    int first = page * PER_PAGE;
    int n = min(PER_PAGE, (int)teams.size() - first);
    for (int i = 0; i < n; i++) {
      const TeamEntry& t = teams[first + i];
      bool picked = favs.contains(FavKind::CfbTeam, t.id.c_str());
      drawButton(tft, cell(i), fitText(tft, t.name, 140, 2).c_str(),
                 picked ? col::accent : col::panel);
    }

    bool redraw = false;
    while (!redraw) {
      TouchPoint p = waitTap();
      if (BACK_BTN.contains(p.x, p.y)) return false;
      if (pages > 1 && bPrev.contains(p.x, p.y) && page > 0) { page--; redraw = true; }
      else if (pages > 1 && bNext.contains(p.x, p.y) && page < pages - 1) { page++; redraw = true; }
      for (int i = 0; i < n && !redraw; i++) {
        if (!cell(i).contains(p.x, p.y)) continue;
        const TeamEntry& t = teams[first + i];
        if (favs.add(FavKind::CfbTeam, t.id.c_str(), t.abbr.c_str(), t.name.c_str())) return true;
      }
    }
  }
}

bool pickCollege(TFT_eSPI& tft, Favs& favs) {
  auto cell = [](int i) {
    return Rect{(int16_t)(12 + (i % 2) * 234), (int16_t)(50 + (i / 2) * 45), 222, 40};
  };
  for (;;) {
    drawTitleBar(tft, "Pick a conference");
    for (int i = 0; i < FBS_CONFERENCE_COUNT; i++) {
      drawButton(tft, cell(i), FBS_CONFERENCES[i].name, col::panel);
    }
    int chosen = -1;
    while (chosen < 0) {
      TouchPoint p = waitTap();
      if (BACK_BTN.contains(p.x, p.y)) return false;
      for (int i = 0; i < FBS_CONFERENCE_COUNT; i++) {
        if (cell(i).contains(p.x, p.y)) chosen = i;
      }
    }
    const Conference& conf = FBS_CONFERENCES[chosen];
    showLoading(tft, String("Loading ") + conf.name + " teams...");
    std::vector<TeamEntry> teams;
    if (!fetchConferenceTeams(conf.id, teams)) {
      showMessage(tft, "Couldn't load teams", "Check your Wi-Fi and try again.", col::danger);
      continue;
    }
    if (pickCollegeTeam(tft, favs, conf.name, teams)) return true;
  }
}

}  // namespace

void runFavouritePicker(TFT_eSPI& tft, Favs& favs, bool allowBack) {
  const Favs original = favs;
  for (;;) {
    if (favs.count >= MAX_FAVS) break;
    drawMenu(tft, favs, allowBack);
    Choice c = waitMenu(favs, allowBack);
    if (c == Choice::Back) {
      favs = original;  // leave without changes
      return;
    }
    if (c == Choice::Done) break;
    switch (c) {
      case Choice::StartOver: favs.count = 0; break;
      case Choice::Cfp: favs.add(FavKind::Cfp, "cfp", "CFP", "CFP"); break;
      case Choice::NflPlayoffs: favs.add(FavKind::NflPlayoffs, "nflpo", "NFL", "NFL Playoffs"); break;
      case Choice::Nfl: pickNfl(tft, favs); break;
      case Choice::College: pickCollege(tft, favs); break;
      default: break;
    }
  }
  saveFavs(favs);
}
