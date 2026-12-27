#include "offseason.h"

#include "fx.h"
#include "leds.h"
#include "logos.h"
#include "teams.h"
#include "time_util.h"
#include "touch.h"
#include "ui.h"

namespace offseason {
namespace {

constexpr uint32_t TICKER_MS = 8000;
constexpr uint32_t ROTATE_MS = 45 * 1000;          // next team
constexpr uint32_t NEWS_FIRST_MS = 3000;           // let the screen settle first
constexpr uint32_t NEWS_EVERY_MS = 2 * 3600000UL;  // the off-season is slow
const Rect GEAR_TAP{392, 0, 88, 90};
const Rect TICKER{30, 204, 420, 66};
constexpr int LOGO_X = 40, RX = 306;  // logo card; centre of the countdown block

const Favs* gFavs = nullptr;
const FavData* gData = nullptr;
std::vector<int> gTeams;
bool on = false;
int cur = 0;  // index into gTeams
std::vector<NewsItem> ticker, news;
int tickerIdx = 0;
uint32_t tickerAt = 0, rotateAt = 0, newsAt = 0;
bool newsOk = false;
long shownDays = -1;

bool isNfl(const Fav& f) { return f.kind == FavKind::NflTeam; }
const char* leagueOf(const Fav& f) { return isNfl(f) ? "nfl" : "college-football"; }

// Labor Day (first Monday in September) gives both openers: the NFL's on
// the Thursday after it, college's big weekend on the Saturday before.
time_t estimateOpener(bool nfl) {
  time_t now = time(nullptr);
  struct tm t;
  localtime_r(&now, &t);
  for (int y = t.tm_year; y <= t.tm_year + 1; y++) {
    struct tm k = {};
    k.tm_year = y, k.tm_mon = 8, k.tm_mday = 1, k.tm_hour = 12, k.tm_isdst = -1;
    mktime(&k);
    int labor = 1 + (8 - k.tm_wday) % 7;  // first Monday
    k = {};
    k.tm_year = y, k.tm_mon = 8, k.tm_isdst = -1;
    k.tm_mday = nfl ? labor + 3 : labor - 2;  // mktime handles Aug 30/31
    k.tm_hour = nfl ? 20 : 12;
    time_t o = mktime(&k);
    if (o > now) return o;
  }
  return now;
}

// The next season's first game: known (ESPN has the schedule) or estimated.
time_t opener(const Fav& f, const FavData& d, bool& known) {
  const Game& g = d.game;
  known = g.valid && g.state == "pre" && g.start > time(nullptr);
  return known ? g.start : estimateOpener(isNfl(f));
}

long daysTo(time_t t) {
  long s = (long)(t - time(nullptr));
  return s <= 0 ? 0 : (s + 86399) / 86400;
}

const Fav& fav() { return gFavs->items[gTeams[cur]]; }
const FavData& dat() { return gData[gTeams[cur]]; }

void buildTicker() {
  ticker.clear();
  std::vector<NewsItem> facts;
  for (int i : gTeams) {
    const Fav& f = gFavs->items[i];
    const FavData& d = gData[i];
    bool known;
    time_t o = opener(f, d, known);
    String name = f.name;
    if (d.record.length()) facts.push_back({"LAST SEASON", name + " went " + d.record});
    if (known) {
      const Game& g = d.game;
      bool home = g.home.id == f.id;
      const Side& opp = home ? g.away : g.home;
      facts.push_back({"FIRST GAME", name + (home ? " host " : " visit ") + opp.name + ", " +
                                         formatKickoff(o, g.timeValid)});
    } else {
      facts.push_back({"SCHEDULE", isNfl(f) ? String("The NFL schedule usually comes out in May")
                                            : String("College schedules fill in over the summer")});
    }
    const teams::Lore* l = teams::find(leagueOf(f), f.id);
    if (l)
      for (int k = 0; k < l->factCount; k++) facts.push_back({"", l->facts[k]});
  }
  // News and facts taking turns.
  for (size_t i = 0; i < max(news.size(), facts.size()); i++) {
    if (i < news.size()) ticker.push_back(news[i]);
    if (i < facts.size()) ticker.push_back(facts[i]);
  }
  tickerIdx = 0;
}

void drawTicker(TFT_eSPI& tft) {
  if (ticker.empty()) return;
  const NewsItem& it = ticker[tickerIdx % ticker.size()];
  drawNewsCard(tft, TICKER, it.tag, it.text);
}

void drawDays(TFT_eSPI& tft) {
  bool known;
  time_t o = opener(fav(), dat(), known);
  long days = daysTo(o);
  shownDays = days;
  tft.fillRect(RX - 110, 92, 220, 52, col::bg);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(col::gold, col::bg);
  tft.drawString(String(days), RX, 118, 7);
  leds::base(leds::Fx::Calendar, fx::vivid(dat().color, col::accent), 0, (uint16_t)min(days, 999L));
}

void drawStatic(TFT_eSPI& tft) {
  const Fav& f = fav();
  const FavData& d = dat();
  uint16_t team = fx::vivid(d.color, col::accent);
  tft.fillScreen(col::bg);
  fx::bigText(tft, "OFF-SEASON", SCREEN_W / 2, 36, 300, TFT_WHITE, 3, team, 1);
  drawGearIcon(tft, 442, 38, col::bg);

  tft.fillRoundRect(LOGO_X - 6, 64, 108, 108, 12, col::card);
  drawLogo(tft, d.teamLogo, LOGO_X, 70, 96, f.abbr);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(col::text, col::bg);
  String name = f.name;
  if (tft.textWidth(name, 4) <= 150) tft.drawString(name, LOGO_X + 48, 188, 4);
  else tft.drawString(fitText(tft, name, 150, 2), LOGO_X + 48, 188, 2);

  bool known;
  time_t o = opener(f, d, known);
  tft.setTextColor(col::muted, col::bg);
  tft.drawString(known ? "DAYS UNTIL KICKOFF" : "DAYS UNTIL THE SEASON", RX, 80, 2);
  String sub;
  if (known) {
    const Game& g = d.game;
    bool home = g.home.id == f.id;
    sub = String(home || g.neutral ? "vs " : "@ ") + (home ? g.away.abbr : g.home.abbr) + ", " +
          formatKickoff(o, g.timeValid);
  } else {
    String day = formatKickoff(o, false);  // "Thu Sep 10, time TBD"
    sub = "Expected around " + day.substring(0, day.indexOf(','));
  }
  tft.drawString(fitText(tft, sub, 250, 2), RX, 160, 2);
  if (gTeams.size() > 1) {  // which of your teams this is
    int n = gTeams.size(), x0 = RX - (n - 1) * 8;
    for (int i = 0; i < n; i++)
      tft.fillCircle(x0 + i * 16, 182, 4, i == cur ? team : col::panelHi);
  }
  tft.drawString("Tap to see your dashboard", SCREEN_W / 2, 290, 2);
  drawDays(tft);
  drawTicker(tft);
}

}  // namespace

void begin(TFT_eSPI& tft, const Favs& favs, const FavData* data, const std::vector<int>& teams) {
  bool sameTeams = teams == gTeams;  // e.g. back from a peek: keep the news
  gFavs = &favs;
  gData = data;
  gTeams = teams;
  if (!sameTeams) {
    cur = 0;
    news.clear();
    newsOk = false;
  }
  on = true;
  if (!newsOk) newsAt = millis() - NEWS_EVERY_MS + NEWS_FIRST_MS;  // fetch shortly
  buildTicker();
  tickerAt = rotateAt = millis();
  drawStatic(tft);
  Serial.printf("[offseason] %d teams, %d ticker lines\n", (int)gTeams.size(), (int)ticker.size());
}

void refresh(TFT_eSPI& tft) {
  if (!on) return;
  buildTicker();
  drawStatic(tft);
}

Tap tick(TFT_eSPI& tft) {
  TouchPoint p;
  if (touchTapped(p)) return GEAR_TAP.contains(p.x, p.y) ? Tap::Settings : Tap::Other;

  bool known;
  if (daysTo(opener(fav(), dat(), known)) != shownDays) drawDays(tft);  // midnight

  if (millis() - newsAt >= NEWS_EVERY_MS) {
    // A few seconds' wait (the spinner shows if it's slow), every 2 hours.
    newsAt = millis();
    std::vector<NewsItem> fresh;
    bool ok = false;
    for (int i : gTeams) {
      const Fav& f = gFavs->items[i];
      Side s;
      s.id = f.id;
      s.abbr = f.abbr;
      s.name = f.name;  // ESPN's short name, as in headlines ("Chiefs")
      ok |= fetchTeamNews(leagueOf(f), s, fresh);
    }
    if (ok) {
      newsOk = true;
      news = fresh;
      buildTicker();
      Serial.printf("[offseason] ticker now %d lines\n", (int)ticker.size());
    }
    tickerAt = millis();
  }
  if (millis() - tickerAt >= TICKER_MS && ticker.size() > 1) {
    tickerAt = millis();
    tickerIdx++;
    drawTicker(tft);
  }
  if (gTeams.size() > 1 && millis() - rotateAt >= ROTATE_MS) {
    rotateAt = millis();
    cur = (cur + 1) % gTeams.size();
    drawStatic(tft);
  }
  return Tap::None;
}

bool active() { return on; }
void stop() { on = false; }

}  // namespace offseason
