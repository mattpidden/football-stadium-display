#include "demo.h"

#include "console.h"
#include "leds.h"
#include "fx.h"
#include "live.h"
#include "dashboard.h"
#include "kickoff.h"
#include "logos.h"
#include "pregame.h"
#include "teams.h"
#include "touch.h"
#include "ui.h"

namespace {

const char* const SCENES[] = {
    "Kickoff welcome", "Live: midfield",   "Red zone + opp TD",
    "Touchdown",       "Field goal",       "Pick six",
    "INT + chain",     "INT (no lore)",    "Sack/fumble/block",
    "Safety + 2-pt",   "Miami 1st down",   "Opp 3rd down",
    "4th quarter",     "Halftime",         "Final + roundup",
    "Game day: MIA",   "Coogs TD + paws",  "Game day: Coogs",
    "Game day: Texans", "Texans: TD/sack/win", "Other banners",
    "Loading screens", "Turnover on downs", "Colours + stoppages",
    "Road trip map",   "National anthem",   "Whole kickoff show",
};

const teams::Lore* miamiLore() { return teams::find("college-football", "2390"); }
const teams::Lore* coogsLore() { return teams::find("college-football", "248"); }
const teams::Lore* texansLore() { return teams::find("nfl", "34"); }

// Texas Tech @ Miami, CFP first round at Hard Rock Stadium (real teams,
// colours, logos and players; the game situation is made up). Miami plays
// the role of "your team", so the celebrations are Miami's.
LiveData mockGame() {
  LiveData d;
  d.ok = true;
  d.eventId = "demo";
  d.league = "college-football";
  d.state = "in";
  d.statusName = "STATUS_IN_PROGRESS";
  d.period = 2;
  d.clock = "4:21";
  d.label = "CFP First Round";
  d.tv = "TNT";
  d.venue = "Hard Rock Stadium";
  d.city = "Miami Gardens";
  d.region = "FL";

  LiveTeam& a = d.away;
  a.id = "2641", a.abbr = "TTU", a.name = "Texas Tech", a.record = "11-2", a.rank = 10;
  a.logo = "https://a.espncdn.com/i/teamlogos/ncaa/500/2641.png";
  a.color = hex565("da291c", 0), a.alt = hex565("000000", 0);
  a.score = 10, a.timeouts = 3, a.lines = {3, 7};

  LiveTeam& h = d.home;
  h.id = "2390", h.abbr = "MIA", h.name = "Miami", h.record = "11-2", h.rank = 7;
  h.logo = "https://a.espncdn.com/i/teamlogos/ncaa/500/2390.png";
  h.color = hex565("f47423", 0), h.alt = hex565("035131", 0);
  h.score = 14, h.timeouts = 2, h.lines = {7, 7};

  d.hasSit = true;
  d.down = 3, d.distance = 6, d.yardLine = 60;  // Miami ball on the TTU 40
  d.possession = "2390";
  d.downDist = "3rd & 6 at TTU 40";
  d.lastPlayId = "1";
  d.lastPlayType = "Pass Reception";
  d.lastPlayText = "(Shotgun) D.Mensah pass short right to M.Toney to the TTU 40 for 12 yards.";
  d.homeWinPct = 0.69f;

  d.leaders[0] = {"PASSING", "D. Mensah", "17/24, 214 YDS, 2 TD", "2390"};
  d.leaders[1] = {"RUSHING", "J. Williams", "12 CAR, 71 YDS", "2641"};
  d.leaders[2] = {"RECEIVING", "M. Toney", "6 REC, 88 YDS, 1 TD", "2390"};
  d.leaderCount = 3;

  d.odds.line = "MIA -3.5", d.odds.homeSpread = -3.5, d.odds.total = 47.5;
  d.odds.homeMl = -170, d.odds.awayMl = 142;
  return d;
}

// {label, away (TTU), home (MIA)}
std::vector<StatLine> mockStats() {
  return {{"Total yards", "187", "231"}, {"Passing", "140", "182"}, {"Rushing", "47", "49"},
          {"1st downs", "10", "13"},     {"3rd downs", "2-6", "4-7"}, {"Turnovers", "1", "0"}};
}

void setTeam(LiveTeam& t, const char* id, const char* abbr, const char* name, const char* logo,
             const char* c1, const char* c2) {
  t.id = id, t.abbr = abbr, t.name = name, t.logo = logo;
  t.color = hex565(c1, 0), t.alt = hex565(c2, 0);
}

// Texas Tech @ Houston at TDECU Stadium (made-up situation).
LiveData mockCoogs() {
  LiveData d = mockGame();
  d.label = "Big 12";
  d.tv = "ESPN2";
  d.venue = "TDECU Stadium", d.city = "Houston", d.region = "TX";
  setTeam(d.home, "248", "HOU", "Houston", "https://a.espncdn.com/i/teamlogos/ncaa/500/248.png",
          "c8102e", "ffffff");
  d.home.rank = 0, d.home.record = "8-4";
  d.odds.line = "HOU -3.5";
  d.home.score = 21, d.away.score = 10;
  d.possession = "248";
  d.lastPlayType = "Passing Touchdown";
  d.lastPlayText = "C.Weigman pass deep right to S.Lewis for 34 yards, TOUCHDOWN.";
  return d;
}

// Colts @ Texans at NRG Stadium (made-up situation).
LiveData mockTexans() {
  LiveData d = mockGame();
  d.league = "nfl";
  d.label = "Week 16";
  d.tv = "CBS";
  d.venue = "NRG Stadium", d.city = "Houston", d.region = "TX";
  setTeam(d.away, "11", "IND", "Colts", "https://a.espncdn.com/i/teamlogos/nfl/500/ind.png",
          "003b75", "ffffff");
  setTeam(d.home, "34", "HOU", "Texans", "https://a.espncdn.com/i/teamlogos/nfl/500/hou.png",
          "021018", "eb0028");
  d.away.rank = d.home.rank = 0;
  d.away.record = "8-7", d.home.record = "10-5";
  d.odds.line = "HOU -3.5";
  d.leaderCount = 0;
  return d;
}

// The game-day screen needs a favourite's next game (the dashboard's data).
Game gameFrom(const LiveData& d, long secsToKickoff) {
  Game g;
  g.valid = true;
  g.eventId = "demo-pregame";
  g.league = d.league;
  g.start = time(nullptr) + secsToKickoff;
  g.state = "pre";
  g.label = d.label, g.tv = d.tv, g.venue = d.venue;
  for (int s = 0; s < 2; s++) {
    const LiveTeam& t = s ? d.home : d.away;
    Side& side = s ? g.home : g.away;
    side.id = t.id, side.abbr = t.abbr, side.name = t.name, side.logo = t.logo, side.rank = t.rank;
  }
  return g;
}

Favs demoFavs() {
  Favs f;
  f.add(FavKind::CfbTeam, "2390", "MIA", "Miami");
  f.add(FavKind::CfbTeam, "248", "HOU", "Houston");
  f.add(FavKind::NflTeam, "34", "HOU", "Texans");
  return f;
}

void ensureLogos(const LiveData& d) {
  for (int size : {96, 40})
    for (bool onBg : {false, true}) {
      ensureLogo(d.away.logo, size, onBg);
      ensureLogo(d.home.logo, size, onBg);
    }
}

// Runs the (animated) game-day screen until it's tapped.
void gameDay(TFT_eSPI& tft, const LiveData& d, uint16_t teamColor, long secs) {
  static FavData fd;  // pregame keeps a pointer to it
  static Favs favs;
  favs = demoFavs();
  fd = FavData();
  fd.loaded = true;
  fd.game = gameFrom(d, secs);
  fd.color = teamColor;
  pregame::begin(tft, favs, fd);
  while (pregame::tick(tft) == pregame::Tap::None) delay(5);
  pregame::stop();
}

// Roundup: animated result page, then the stats pages, one per tap.
void roundup(TFT_eSPI& tft, const LiveData& d, const teams::Lore* lore) {
  auto stats = mockStats();
  live::drawRoundupPage(tft, d, stats, 0, lore, 0);
  TouchPoint p;
  bool tapped = false;
  for (int phase = 1; !tapped; phase++) {
    fx::marquee(tft, phase, col::bg);
    uint32_t t0 = millis();
    while (!tapped && millis() - t0 < 140) {
      tapped = touchTapped(p);
      delay(5);
    }
  }
  for (int page = 1; page < live::ROUNDUP_PAGES; page++) {
    live::drawRoundupPage(tft, d, stats, page, lore, 0);
    if (page < live::ROUNDUP_PAGES - 1) {
      while (!touchTapped(p)) delay(5);
    }
  }
}

// Hold the current screen until tapped (or another demo is requested).
void hold(TFT_eSPI& tft) {
  TouchPoint p;
  while (!touchTapped(p)) delay(5);
}

// A few snaps of a drive before a score, so the field LEDs' markers move and
// the touchdown replay has a drive to show. yardLine counts from the home
// goal line; each step is shown for 1.8 s.
struct DriveStep {
  int yardLine, down, distance;
  const char* text;
};
void drive(TFT_eSPI& tft, LiveData d, const char* possession,
           std::initializer_list<DriveStep> steps) {
  d.possession = possession;
  d.redZone = false;
  for (const DriveStep& s : steps) {
    d.yardLine = s.yardLine, d.down = s.down, d.distance = s.distance, d.downDist = s.text;
    live::drawLiveScreen(tft, d, true);
    delay(1800);
  }
}

// A real game for the kickoff show: the first favourite's next one that's set,
// else a bowl game.
Game showGame() {
  for (const FavGame& f : dashboardFavGames())
    if (f.game.state != "post" && f.game.home.logo.length()) return f.game;
  Game g;
  g.eventId = "401874431", g.league = "college-football";  // Baylor v Missouri, Texas Bowl
  return g;
}

Rect sceneRect(int i) {
  return {(int16_t)(12 + (i % 3) * 156), (int16_t)(47 + (i / 3) * 30), 146, 27};
}

}  // namespace

const int PREVIEW_SCENE_COUNT = sizeof(SCENES) / sizeof(SCENES[0]);

void runPreviewScene(TFT_eSPI& tft, int scene) {
  if (scene == 21) {  // every loading screen, one per tap
    const char* const L[][2] = {
        {"Setting the game clock", "Syncing the time"},
        {"Scanning the airwaves", "Looking for Wi-Fi networks"},
        {"Joining the huddle", "Connecting to Home WiFi"},
        {"Fetching the Miami roster", "Getting the next game"},
        {"Scouting Houston", "Getting the next game"},
        {"Studying Texans game film", "Getting the next game"},
        {"Checking the 49ers schedule", "Getting the next game"},
        {"Pumping up the Chiefs footballs", "Getting the next game"},
        {"Seeding the playoff bracket", "Getting the next game"},
        {"Drawing up the playoff picture", "Getting the next game"},
        {"Calling the league office", "Loading NFL teams"},
        {"Recruiting the Big Ten", "Loading teams"},
        {"Heading to the stadium", "Loading the live game"},
        {"Warming up", "Loading the preview"},
    };
    for (auto& l : L) {
      showLoading(tft, l[0], l[1]);
      hold(tft);
    }
    return;
  }
  showLoading(tft, "Warming up", "Loading the preview");
  if (scene == 25) {
    fx::anthem(tft);
    return;
  }
  if (scene == 24 || scene == 26) {
    kickoff::preview(tft, showGame(), scene == 24);
    return;
  }
  LiveData d = mockGame();
  ensureLogos(d);

  switch (scene) {
    case 0: {  // kickoff
      d.period = 1, d.clock = "15:00";
      d.away.score = d.home.score = 0;
      d.away.lines = d.home.lines = {};
      d.away.timeouts = d.home.timeouts = 3;
      d.down = 0, d.yardLine = 65, d.downDist = "", d.lastPlayText = "";
      d.homeWinPct = 0.22f;
      fx::welcome(tft, d);
      live::drawLiveScreen(tft, d, true);
      break;
    }
    case 1:
      live::drawLiveScreen(tft, d, true);
      break;
    case 2: {  // Texas Tech driving, 1st & goal at the Miami 8
      d.possession = "2641";
      d.down = 1, d.distance = 8, d.yardLine = 8;
      d.downDist = "1st & Goal at MIA 8";
      d.redZone = true;
      d.away.timeouts = 1;
      d.clock = "0:48";
      d.lastPlayType = "Rush";
      d.lastPlayText = "J.Williams rush up the middle to the MIA 8 for 31 yards (K.Bonner).";
      d.homeWinPct = 0.56f;
      drive(tft, d, "2641", {{70, 1, 10, "1st & 10 at TTU 30"}, {39, 1, 10, "1st & 10 at MIA 39"}});
      live::drawLiveScreen(tft, d, true);
      hold(tft);
      // Texas Tech scores. Not our team: no screen animation, but the field
      // LEDs replay the drive in TTU red and the end zone pulses.
      d.away.score += 6;
      d.down = 0, d.downDist = "";
      d.lastPlayType = "Rushing Touchdown";
      d.lastPlayText = "J.Williams rush up the middle for 8 yards, TOUCHDOWN.";
      leds::fieldPlay(leds::FieldFx::Notice, fx::vivid(d.away), 0, 1, 1);
      live::drawLiveScreen(tft, d, true);
      break;
    }
    case 3:
      d.home.score = 21;
      d.lastPlayType = "Rushing Touchdown";
      d.lastPlayText = "M.Fletcher Jr. up the middle for 4 yards, TOUCHDOWN. W.Rocha extra point is GOOD.";
      drive(tft, mockGame(), "2390",
            {{25, 1, 10, "1st & 10 at MIA 25"}, {60, 1, 10, "1st & 10 at TTU 40"},
             {84, 2, 4, "2nd & 4 at TTU 16"}, {96, 1, 4, "1st & Goal at TTU 4"}});
      fx::score(tft, fx::ScoreKind::Touchdown, d, true, miamiLore());
      live::drawLiveScreen(tft, d, true);
      break;
    case 4:
      d.home.score = 17;
      d.lastPlayType = "Field Goal Good";
      d.lastPlayText = "W.Rocha 47 yard field goal is GOOD.";
      fx::score(tft, fx::ScoreKind::FieldGoal, d, true, miamiLore());
      live::drawLiveScreen(tft, d, true);
      break;
    case 5:
      d.home.score = 21;
      d.lastPlayType = "Interception Return Touchdown";
      d.lastPlayText = "T.Castellanos pass short left INTERCEPTED by K.Bonner at the TTU 38, returned 38 yards, TOUCHDOWN.";
      drive(tft, mockGame(), "2641", {{70, 1, 10, "1st & 10 at TTU 30"}, {62, 2, 2, "2nd & 2 at TTU 38"}});
      fx::score(tft, fx::ScoreKind::PickSix, d, true, miamiLore());
      live::drawLiveScreen(tft, d, true);
      break;
    case 6:  // Miami picks it off: the chain comes out
      d.possession = "2390";
      d.lastPlayType = "Pass Interception Return";
      d.lastPlayText = "T.Castellanos pass deep middle INTERCEPTED by K.Bonner at the MIA 22, returned 14 yards.";
      fx::takeaway(tft, d, true, true, miamiLore());
      live::drawLiveScreen(tft, d, true);
      break;
    case 7:  // a team without lore: just the pick
      d.possession = "2641";
      d.lastPlayType = "Pass Interception Return";
      d.lastPlayText = "D.Mensah pass short right INTERCEPTED by J.Robinson at the TTU 30.";
      fx::takeaway(tft, d, false, true, nullptr);
      live::drawLiveScreen(tft, d, true);
      break;
    case 8:
      fx::banner(tft, "SACK!", fx::vivid(d.home), true);
      fx::takeaway(tft, d, false, false, nullptr);  // fumble recovered, no chain
      fx::banner(tft, "BLOCKED!", fx::vivid(d.home), true);
      live::drawLiveScreen(tft, d, true);
      break;
    case 9:
      d.home.score = 16;
      d.lastPlayText = "T.Castellanos sacked in the end zone by C.Pruitt for a loss of 7 yards, SAFETY.";
      fx::score(tft, fx::ScoreKind::Safety, d, true, miamiLore());
      d.home.score = 23;
      d.lastPlayText = "TWO-POINT CONVERSION ATTEMPT. D.Mensah pass to M.Toney is complete. ATTEMPT SUCCEEDS.";
      fx::score(tft, fx::ScoreKind::TwoPoint, d, true, miamiLore());
      live::drawLiveScreen(tft, d, true);
      break;
    case 10:  // Miami moves the chains
      d.down = 1, d.distance = 10, d.yardLine = 72;
      d.downDist = "1st & 10 at TTU 28";
      d.lastPlayText = "D.Mensah pass short middle to M.Toney to the TTU 28 for 12 yards.";
      fx::firstDown(tft, d, true, *miamiLore());
      live::drawLiveScreen(tft, d, true);
      break;
    case 11:  // Texas Tech facing 3rd down
      d.possession = "2641";
      d.down = 3, d.distance = 7, d.yardLine = 70;
      d.downDist = "3rd & 7 at TTU 30";
      d.lastPlayText = "J.Williams rush left to the TTU 30 for 1 yard (R.Bethune).";
      fx::darkSide(tft, d.away);
      live::drawLiveScreen(tft, d, true);
      break;
    case 12:
      d.period = 4, d.clock = "15:00";
      d.home.lines = {7, 7, 3}, d.away.lines = {3, 7, 0};
      d.home.score = 17, d.away.score = 10;
      fx::fourthQuarter(tft, d.home, miamiLore()->fourthQuarter);
      live::drawLiveScreen(tft, d, true);
      break;
    case 13: {
      d.statusName = "STATUS_HALFTIME";
      d.clock = "0:00";
      fx::halftimeIntro(tft, d);
      auto stats = mockStats();
      for (int page = 0; page < live::SUMMARY_PAGES; page++) {
        live::drawSummaryScreen(tft, d, stats, "HALFTIME", page);
        if (page < live::SUMMARY_PAGES - 1) hold(tft);
      }
      break;
    }
    case 14:
      d.state = "post";
      d.statusName = "STATUS_FINAL";
      d.home.score = 27, d.away.score = 20;
      d.home.lines = {7, 7, 3, 10}, d.away.lines = {3, 7, 7, 3};
      fx::victory(tft, d, true, miamiLore());
      roundup(tft, d, miamiLore());
      break;
    case 15:
      gameDay(tft, d, d.home.color, 47 * 60 + 12);
      return;
    case 16: {
      LiveData c = mockCoogs();
      ensureLogos(c);
      drive(tft, c, "248", {{30, 1, 10, "1st & 10 at HOU 30"}, {66, 1, 10, "1st & 10 at TTU 34"}});
      fx::score(tft, fx::ScoreKind::Touchdown, c, true, coogsLore());
      live::drawLiveScreen(tft, c, true);
      hold(tft);
      // A Cougar interception: paws up.
      c.lastPlayType = "Pass Interception Return";
      c.lastPlayText = "B.Morton pass deep left INTERCEPTED by J.Jackson at the HOU 12.";
      fx::takeaway(tft, c, true, true, coogsLore());
      live::drawLiveScreen(tft, c, true);
      break;
    }
    case 17: {
      LiveData c = mockCoogs();
      ensureLogos(c);
      gameDay(tft, c, c.home.color, 12 * 60 + 40);
      return;
    }
    case 18: {
      LiveData t = mockTexans();
      ensureLogos(t);
      gameDay(tft, t, t.home.color, 27 * 60 + 3);
      return;
    }
    case 19: {
      LiveData t = mockTexans();
      ensureLogos(t);
      // Kickoff at NRG, a Texans touchdown (BATTLE RED!), a sack (bulls on parade), the win.
      t.venue = "NRG Stadium";
      fx::welcome(tft, t, texansLore());
      t.possession = "34";
      t.lastPlayType = "Passing Touchdown";
      t.lastPlayText = "C.Stroud pass deep right to N.Collins for 41 yards, TOUCHDOWN.";
      fx::score(tft, fx::ScoreKind::Touchdown, t, true, texansLore());
      t.lastPlayType = "Sack";
      t.lastPlayText = "D.Jones sacked by W.Anderson Jr. at the IND 22 for -8 yards.";
      fx::banner(tft, "SACK!", fx::vivid(t.home), true);
      fx::defensiveStop(tft, t.home, texansLore(), true);
      t.state = "post";
      t.statusName = "STATUS_FINAL";
      t.home.score = 24, t.away.score = 17;
      t.home.lines = {7, 3, 7, 7}, t.away.lines = {0, 10, 0, 7};
      fx::victory(tft, t, true, texansLore());
      roundup(tft, t, texansLore());
      break;
    }
    case 20:
      fx::score(tft, fx::ScoreKind::ExtraPoint, d, true);
      fx::banner(tft, "NO GOOD!", fx::vivid(d.home));
      fx::banner(tft, "TWO-MINUTE WARNING", col::gold);
      live::drawLiveScreen(tft, d, true);
      break;
    case 22:  // Miami stuffs Texas Tech on 4th & 2
      d.possession = "2390";
      d.down = 1, d.distance = 10, d.yardLine = 66;
      d.downDist = "1st & 10 at TTU 34";
      d.lastPlayType = "Rush";
      d.lastPlayText = "J.Williams rush up the middle to the TTU 34 for 1 yard (R.Bethune, A.Mesidor).";
      fx::turnoverOnDowns(tft, d, true);
      live::drawLiveScreen(tft, d, true);
      break;
    case 23: {  // Iowa (gold) and Texas (burnt orange): colours that used to vanish
      LiveData g = mockGame();
      g.label = "CFP First Round";
      g.venue = "Neyland Stadium", g.city = "Knoxville", g.region = "TN";
      setTeam(g.away, "2294", "IOWA", "Iowa", "https://a.espncdn.com/i/teamlogos/ncaa/500/2294.png",
              "231f20", "fcd116");
      setTeam(g.home, "2633", "TENN", "Tennessee",
              "https://a.espncdn.com/i/teamlogos/ncaa/500/2633.png", "ff8200", "ffffff");
      g.away.rank = 11, g.home.rank = 6, g.away.record = g.home.record = "10-2";
      g.away.score = 3, g.home.score = 0, g.away.lines = {3}, g.home.lines = {0};
      ensureLogos(g);
      g.lastPlayText = "D.Gill 41 yard field goal is GOOD.";
      fx::score(tft, fx::ScoreKind::FieldGoal, g, false);
      LiveData tx = g;
      setTeam(tx.home, "251", "TEX", "Texas", "https://a.espncdn.com/i/teamlogos/ncaa/500/251.png",
              "af5c37", "ffffff");
      ensureLogos(tx);
      tx.home.score = 3;
      tx.lastPlayText = "M.Kelly 38 yard field goal is GOOD.";
      fx::score(tft, fx::ScoreKind::FieldGoal, tx, true);
      // Stoppages, one per tap.
      g.possession = "2294";
      const char* const STOPS[][4] = {  // type, text, team, downDist
          {"Timeout", "Timeout Iowa, clock 11:43", "2294", ""},
          {"Official Timeout", "Official Timeout at 06:19.", "", ""},
          {"Penalty", "PENALTY on TENN-J.Smith, Defensive Offside, 5 yards, enforced at IOWA 30.", "2633", ""},
          {"Timeout", "Timeout #2 by TENN at 04:12.", "2633", "3rd & 4 at IOWA 35"},
          {"Two-minute warning", "Two-Minute Warning", "", ""},
          {"Rushing Touchdown", "K.Johnson 12 yard run, TOUCHDOWN.", "2294", ""},
          {"End Period", "END QUARTER 1", "", ""},
      };
      for (auto& st : STOPS) {
        g.lastPlayId = st[0];
        g.lastPlayType = st[0];
        g.lastPlayText = st[1];
        g.lastPlayTeam = st[2];
        g.downDist = st[3];
        live::drawLiveScreen(tft, g, true);
        hold(tft);
      }
      return;
    }
    default:
      return;
  }
  hold(tft);
}

void runPreviewMenu(TFT_eSPI& tft) {
  for (;;) {
    leds::off();
    tft.fillScreen(col::bg);
    drawHeader(tft, "Preview live screens", "Back");
    for (int i = 0; i < PREVIEW_SCENE_COUNT; i++) {
      drawButton(tft, sceneRect(i), SCENES[i], col::panelHi, col::text, 2);
    }
    TouchPoint p;
    int scene = -1;
    while (scene < 0) {
      if (consoleTakeDemo(scene)) break;
      if (!touchTapped(p)) {
        delay(5);
        continue;
      }
      if (BACK_TAP.contains(p.x, p.y)) return;
      for (int i = 0; i < PREVIEW_SCENE_COUNT; i++) {
        if (sceneRect(i).contains(p.x, p.y)) scene = i;
      }
    }
    runPreviewScene(tft, scene);
  }
}
