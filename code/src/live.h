#pragma once
#include <TFT_eSPI.h>

#include <vector>

#include "espn.h"
#include "favs.h"
#include "teams.h"

// Full-screen live game view. Takes over from the dashboard while one of the
// favourites is playing, polls ESPN every 10 s, and plays the animations
// (kickoff, scores, turnovers, halftime, full time).
namespace live {

// ---- rendering (also used by the preview screens) ----
void drawLiveScreen(TFT_eSPI& tft, const LiveData& d, bool full);
// Halftime / full-time screen; pages cycle team stats, leaders, quarter scores.
void drawSummaryScreen(TFT_eSPI& tft, const LiveData& d, const std::vector<StatLine>& stats,
                       const char* title, int page);
constexpr int SUMMARY_PAGES = 3;
// Post-game roundup (an hour after the final): a result page with marquee
// lights (animate with fx::marquee), then the stats pages.
void drawRoundupPage(TFT_eSPI& tft, const LiveData& d, const std::vector<StatLine>& stats,
                     int page, const teams::Lore* winnerLore, int phase);
constexpr int ROUNDUP_PAGES = SUMMARY_PAGES + 1;

// The stadium model's field LEDs for this moment of the game: line of
// scrimmage (blue), first down line (yellow). The away team is
// always shown attacking the yard-120 end (right on the calibration diagram).
void fieldLights(const LiveData& d);

// ---- controller ----
enum class Result { Continue, Ended, OpenSettings };

// Starts following `g` (a favourite's game that has kicked off).
void begin(const Favs& favs, const Game& g);
void stop();
bool active();
bool following(const String& eventId);
// True once a game's final screen has been shown (so it isn't re-opened).
bool finished(const String& eventId);
Result tick(TFT_eSPI& tft);
void redraw(TFT_eSPI& tft);

}  // namespace live
