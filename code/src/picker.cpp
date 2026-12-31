#include "picker.h"

#include <vector>

#include "espn.h"
#include "net.h"
#include "touch.h"
#include "ui.h"

namespace {

// Fetched once per visit to the team screens, and let go afterwards (they'd
// take up to ~10 KB).
std::vector<TeamGroup> nflDivisions;
std::vector<std::vector<TeamEntry>> confTeams;
struct TeamLists {
  TeamLists() { confTeams.resize(FBS_CONFERENCE_COUNT); }
  ~TeamLists() {
    std::vector<TeamGroup>().swap(nflDivisions);
    std::vector<std::vector<TeamEntry>>().swap(confTeams);
  }
};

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

// wizard = first-time setup (picks several in a row, with Done / Start over);
// otherwise it adds just one team, from the "Your teams" screen.
void drawMenu(TFT_eSPI& tft, const Favs& favs, bool allowBack, bool wizard = true) {
  tft.fillScreen(col::bg);
  char title[48];
  if (!wizard) snprintf(title, sizeof(title), "Add a team (#%d)", favs.count + 1);
  else if (favs.count == 0) snprintf(title, sizeof(title), "Pick your favourite team");
  else snprintf(title, sizeof(title), "Pick favourite #%d", favs.count + 1);
  drawHeader(tft, title, allowBack ? "Back" : nullptr);

  String sub;
  if (favs.count == 0) {
    sub = "Follow up to " + String(MAX_FAVS) + ". The next game gets the big card.";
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
  if (wizard && favs.count > 0) {
    drawButton(tft, bDone, "No more, done", col::accent, col::text, 4);
    drawButton(tft, bReset, "Start over", col::panel);
  }
}

Choice waitMenu(const Favs& favs, bool allowBack, bool wizard = true) {
  for (;;) {
    TouchPoint p = waitTap();
    if (allowBack && BACK_TAP.contains(p.x, p.y)) return Choice::Back;
    if (bNfl.contains(p.x, p.y)) return Choice::Nfl;
    if (bCollege.contains(p.x, p.y)) return Choice::College;
    if (bCfp.contains(p.x, p.y) && !favs.contains(FavKind::Cfp, "cfp")) return Choice::Cfp;
    if (bNflPo.contains(p.x, p.y) && !favs.contains(FavKind::NflPlayoffs, "nflpo"))
      return Choice::NflPlayoffs;
    if (wizard && favs.count > 0 && bDone.contains(p.x, p.y)) return Choice::Done;
    if (wizard && favs.count > 0 && bReset.contains(p.x, p.y)) return Choice::StartOver;
  }
}

// -------------------------------------------------------------- NFL grid --
// All 32 teams on one screen: a row per division, 4 teams per row.
bool pickNfl(TFT_eSPI& tft, Favs& favs) {
  if (nflDivisions.empty()) {
    showLoading(tft, "Calling the league office", "Loading NFL teams");
    NetForeground fg;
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
    if (BACK_TAP.contains(p.x, p.y)) return false;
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
      if (BACK_TAP.contains(p.x, p.y)) return false;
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
      if (BACK_TAP.contains(p.x, p.y)) return false;
      for (int i = 0; i < FBS_CONFERENCE_COUNT; i++) {
        if (cell(i).contains(p.x, p.y)) chosen = i;
      }
    }
    const Conference& conf = FBS_CONFERENCES[chosen];
    std::vector<TeamEntry>& teams = confTeams[chosen];
    if (teams.empty()) {
      showLoading(tft, String("Recruiting the ") + conf.name, "Loading teams");
      NetForeground fg;
      if (!fetchConferenceTeams(conf.id, teams)) {
        teams.clear();
        showMessage(tft, "Couldn't load teams", "Check your Wi-Fi and try again.", col::danger);
        continue;
      }
    }
    if (pickCollegeTeam(tft, favs, conf.name, teams)) return true;
  }
}

// Adds one team (or playoff). Back returns without adding.
void addOne(TFT_eSPI& tft, Favs& favs) {
  for (;;) {
    drawMenu(tft, favs, true, false);
    Choice c = waitMenu(favs, true, false);
    int before = favs.count;
    switch (c) {
      case Choice::Back: return;
      case Choice::Cfp: favs.add(FavKind::Cfp, "cfp", "CFP", "CFP"); break;
      case Choice::NflPlayoffs: favs.add(FavKind::NflPlayoffs, "nflpo", "NFL", "NFL Playoffs"); break;
      case Choice::Nfl: pickNfl(tft, favs); break;
      case Choice::College: pickCollege(tft, favs); break;
      default: break;
    }
    if (favs.count > before) return;
  }
}

// ------------------------------------------------------------ your teams --
// The current favourites in order: move one up, remove one, or add another.
// Back throws away the changes, Save keeps them.
const Rect bSave{SCREEN_W - 90, 6, 84, 32};
const Rect bAdd{12, 278, 456, 36};
Rect rowRect(int i) { return {12, (int16_t)(46 + i * 46), 456, 42}; }
Rect upRect(int i) { return {300, (int16_t)(46 + i * 46 + 4), 70, 34}; }
Rect removeRect(int i) { return {376, (int16_t)(46 + i * 46 + 4), 86, 34}; }

const char* kindLabel(FavKind k) {
  switch (k) {
    case FavKind::NflTeam: return "NFL";
    case FavKind::CfbTeam: return "College";
    case FavKind::Cfp: return "Playoff";
    default: return "Playoffs";
  }
}

void drawYourTeams(TFT_eSPI& tft, const Favs& favs) {
  tft.fillScreen(col::bg);
  drawHeader(tft, "Your teams", "Back");
  drawButton(tft, bSave, "Save", col::accent, col::text, 2);
  for (int i = 0; i < favs.count; i++) {
    Rect r = rowRect(i);
    tft.fillRoundRect(r.x, r.y, r.w, r.h, 8, col::panel);
    tft.setTextDatum(ML_DATUM);
    tft.setTextColor(i == 0 ? col::gold : col::muted, col::panel);
    tft.drawString("#" + String(i + 1), r.x + 10, r.y + r.h / 2 + 1, 4);
    tft.setTextColor(col::text, col::panel);
    tft.drawString(fitText(tft, favs.items[i].name, 170, 4), r.x + 56, r.y + r.h / 2 + 1, 4);
    tft.setTextColor(col::muted, col::panel);
    tft.setTextDatum(MR_DATUM);
    tft.drawString(kindLabel(favs.items[i].kind), upRect(i).x - 10, r.y + r.h / 2, 2);
    if (i > 0) drawButton(tft, upRect(i), "Move up", col::panelHi, col::text, 2);
    drawButton(tft, removeRect(i), "Remove", col::danger, col::text, 2);
  }
  if (favs.count == 0) drawCentered(tft, "No teams yet", 150, 4, col::muted, col::bg);
  if (favs.count < MAX_FAVS) {
    drawButton(tft, bAdd, "+  Add a team", col::panelHi, col::text, 4);
  } else {
    drawCentered(tft, String(favs.count) + " of " + String(MAX_FAVS) + ". Remove one to add another.", 296, 2, col::muted, col::bg);
  }
}

void runYourTeams(TFT_eSPI& tft, Favs& favs) {
  const Favs original = favs;
  for (;;) {
    drawYourTeams(tft, favs);
    bool redraw = false;
    while (!redraw) {
      TouchPoint p = waitTap();
      if (BACK_TAP.contains(p.x, p.y)) {
        favs = original;
        return;
      }
      if (bSave.contains(p.x, p.y)) {
        saveFavs(favs);
        return;
      }
      if (favs.count < MAX_FAVS && bAdd.contains(p.x, p.y)) {
        addOne(tft, favs);
        redraw = true;
      }
      for (int i = 0; i < favs.count && !redraw; i++) {
        if (i > 0 && upRect(i).contains(p.x, p.y)) {
          Fav t = favs.items[i - 1];
          favs.items[i - 1] = favs.items[i];
          favs.items[i] = t;
          redraw = true;
        } else if (removeRect(i).contains(p.x, p.y)) {
          for (int j = i; j < favs.count - 1; j++) favs.items[j] = favs.items[j + 1];
          favs.count--;
          redraw = true;
        }
      }
    }
  }
}

}  // namespace

void runFavouritePicker(TFT_eSPI& tft, Favs& favs, bool allowBack) {
  TeamLists loaded;
  // From Settings, with teams already chosen: edit the list.
  if (allowBack && favs.count > 0) {
    runYourTeams(tft, favs);
    return;
  }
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
