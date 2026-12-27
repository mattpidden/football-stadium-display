#pragma once
#include <TFT_eSPI.h>

#include <vector>

#include "espn.h"
#include "favs.h"

// The off-season screen, for when none of your favourites plays for weeks:
// a countdown to the next season's kickoff, a ticker of team news (the draft,
// signings, transfers) and team lore, and the stand LEDs as a calendar (one
// LED per day to go, today's breathing). Rotates between your teams.
namespace offseason {

constexpr long GAP_SECS = 45L * 86400;  // no game sooner than this: off-season

enum class Tap { None, Settings, Other };

// `data` is the dashboard's array (it must outlive the screen); `teams` are
// the favourites (indexes into it) to rotate through.
void begin(TFT_eSPI& tft, const Favs& favs, const FavData* data, const std::vector<int>& teams);
// The dashboard's data changed: redraw with it.
void refresh(TFT_eSPI& tft);
Tap tick(TFT_eSPI& tft);
bool active();
void stop();

}  // namespace offseason
