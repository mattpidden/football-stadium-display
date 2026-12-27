#include "pregame.h"

#include <vector>

#include "leds.h"
#include "fx.h"
#include "logos.h"
#include "teams.h"
#include "time_util.h"
#include "touch.h"
#include "ui.h"

namespace pregame {
namespace {

constexpr uint32_t BULB_MS = 140;
constexpr uint32_t TICKER_MS = 7000;
constexpr uint32_t NEWS_FIRST_MS = 2500;        // let the screen settle before fetching
constexpr uint32_t NEWS_EVERY_MS = 30 * 60000;  // injury reports and news change
const Rect GEAR{412, 16, 56, 50};
const Rect GEAR_TAP{392, 0, 88, 90};  // generous: the whole top-right corner
const Rect TICKER{30, 204, 420, 66};

const FavData* gData = nullptr;
const Favs* gFavs = nullptr;
bool on = false;
String eventId;
std::vector<NewsItem> ticker;
std::vector<NewsItem> news;  // from ESPN, mixed into the ticker
uint32_t newsAt = 0;
int tickerIdx = 0;
uint32_t tickerAt = 0, bulbAt = 0;
int phase = 0;
long shownRem = -999999;

bool favTeam(const Favs& favs, const String& league, const String& id) {
  for (int i = 0; i < favs.count; i++) {
    const Fav& f = favs.items[i];
    bool lg = (f.kind == FavKind::NflTeam && league == "nfl") ||
              (f.kind == FavKind::CfbTeam && league == "college-football");
    if (lg && id == f.id) return true;
  }
  return false;
}

// Game facts first, then the news and our team's lore taking turns.
void buildTicker(const Favs& favs, const Game& g) {
  ticker.clear();
  if (g.label.length()) ticker.push_back({"", g.label});
  if (g.tv.length()) ticker.push_back({"", "Watch on " + g.tv});
  if (g.venue.length()) ticker.push_back({"", "Live from " + g.venue});
  std::vector<NewsItem> lore;
  for (const Side* s : {&g.home, &g.away}) {
    if (!favTeam(favs, g.league, s->id)) continue;
    const teams::Lore* l = teams::find(g.league, s->id);
    if (!l) continue;
    for (int i = 0; i < l->factCount; i++) lore.push_back({"", l->facts[i]});
  }
  for (size_t i = 0; i < max(news.size(), lore.size()); i++) {
    if (i < news.size()) ticker.push_back(news[i]);
    if (i < lore.size()) ticker.push_back(lore[i]);
  }
}

void drawTicker(TFT_eSPI& tft) {
  if (ticker.empty()) {
    tft.fillRoundRect(TICKER.x, TICKER.y, TICKER.w, TICKER.h, 10, col::card);
    return;
  }
  const NewsItem& item = ticker[tickerIdx % ticker.size()];
  drawNewsCard(tft, TICKER, item.tag, item.text);
}

void drawCountdown(TFT_eSPI& tft, long rem) {
  const int cy = 122;
  tft.fillRect(138, cy - 30, 204, 60, col::bg);
  tft.setTextDatum(MC_DATUM);
  if (rem <= 0) {
    tft.setTextColor(col::gold, col::bg);
    tft.drawString("ANY MINUTE", SCREEN_W / 2, cy, 4);
    return;
  }
  char buf[12];
  if (rem >= 3600) snprintf(buf, sizeof(buf), "%ld:%02ld:%02ld", rem / 3600, rem % 3600 / 60, rem % 60);
  else snprintf(buf, sizeof(buf), "%02ld:%02ld", rem / 60, rem % 60);
  tft.setTextColor(rem <= 300 ? col::gold : col::text, col::bg);
  tft.drawString(buf, SCREEN_W / 2, cy, 7);
}

void drawSide(TFT_eSPI& tft, const Side& s, int x) {
  tft.fillRoundRect(x - 6, 64, 108, 108, 12, col::card);  // logos are blended onto the card colour
  drawLogo(tft, s.logo, x, 70, 96, s.abbr);
  if (s.rank) {
    drawButton(tft, Rect{(int16_t)(x - 6), 60, 36, 20}, ("#" + String(s.rank)).c_str(), col::gold,
               TFT_BLACK, 2);
  }
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(col::text, col::bg);
  String name = s.name;
  if (tft.textWidth(name, 4) <= 150) tft.drawString(name, x + 48, 188, 4);
  else tft.drawString(fitText(tft, name, 150, 2), x + 48, 188, 2);
}

void drawStatic(TFT_eSPI& tft) {
  const Game& g = gData->game;
  tft.fillScreen(col::bg);
  uint16_t team = fx::vivid(gData->color, col::live);
  fx::bigText(tft, "GAME DAY", SCREEN_W / 2, 44, 260, TFT_WHITE, 3, team, 1);
  drawGearIcon(tft, GEAR.x + 30, 38, col::bg);

  drawSide(tft, g.away, 34);
  drawSide(tft, g.home, SCREEN_W - 34 - 96);

  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(col::muted, col::bg);
  tft.drawString("KICKOFF IN", SCREEN_W / 2, 80, 2);
  tft.drawString(fitText(tft, formatKickoff(g.start, g.timeValid), 200, 2), SCREEN_W / 2, 160, 2);
  tft.drawString(g.neutral ? "vs" : "@", SCREEN_W / 2, 184, 4);

  String where = g.tv;
  if (g.venue.length()) where += (where.length() ? "  -  " : "") + g.venue;
  tft.drawString(fitText(tft, where, 420, 2), SCREEN_W / 2, 287, 2);

  drawTicker(tft);
  shownRem = -999999;
  fx::marquee(tft, phase, col::bg);
}

}  // namespace

void begin(TFT_eSPI& tft, const Favs& favs, const FavData& data) {
  leds::base(leds::Fx::Marquee, rgb(255, 214, 90), 0, BULB_MS);  // the stand chases with the screen
  gData = &data;
  gFavs = &favs;
  on = true;
  if (eventId != data.game.eventId || news.empty()) {  // a different game, or none yet
    news.clear();
    newsAt = millis() - NEWS_EVERY_MS + NEWS_FIRST_MS;  // fetch shortly
  }  // else back from the dashboard or Settings: the news we have is still fresh
  eventId = data.game.eventId;
  buildTicker(favs, data.game);
  tickerIdx = 0;
  tickerAt = bulbAt = millis();
  drawStatic(tft);
  Serial.printf("[pregame] %s, %d ticker lines\n", eventId.c_str(), (int)ticker.size());
}

Tap tick(TFT_eSPI& tft) {
  TouchPoint p;
  if (touchTapped(p)) return GEAR_TAP.contains(p.x, p.y) ? Tap::Settings : Tap::Other;

  if (millis() - bulbAt >= BULB_MS) {
    bulbAt = millis();
    fx::marquee(tft, ++phase, col::bg);
  }
  long rem = (long)(gData->game.start - time(nullptr));
  if (rem < 0) rem = 0;
  if (rem != shownRem) {
    drawCountdown(tft, rem);
    shownRem = rem;
  }
  if (millis() - newsAt >= NEWS_EVERY_MS) {
    // Blocks for a few seconds (the bulbs pause), every half hour.
    newsAt = millis();
    std::vector<NewsItem> fresh;
    if (fetchGameNews(gData->game, fresh) && !fresh.empty()) {
      news = fresh;
      buildTicker(*gFavs, gData->game);
      Serial.printf("[pregame] ticker now %d lines\n", (int)ticker.size());
    }
    bulbAt = tickerAt = millis();
  }
  if (millis() - tickerAt >= TICKER_MS && ticker.size() > 1) {
    tickerAt = millis();
    tickerIdx++;
    drawTicker(tft);
  }
  return Tap::None;
}

bool showing(const String& id) { return on && id == eventId; }
bool active() { return on; }
void stop() { on = false; }

}  // namespace pregame
