#pragma once
#include <TFT_eSPI.h>

#include "espn.h"
#include "favs.h"

// "GAME DAY" screen for the last half hour before the next kickoff (a favourite's
// or a picked game): chasing
// marquee lights, a big countdown, and a ticker of game facts and team lore.
namespace pregame {

constexpr long WINDOW_SECS = 30 * 60;  // shown this long before kickoff

enum class Tap { None, Settings, Other };

// Draws the screen for `data`'s next game. `data` must outlive the screen
// (it belongs to the dashboard), so a changed kickoff time is picked up.
void begin(TFT_eSPI& tft, const Favs& favs, const FavData& data);
// Call often: runs the lights, the countdown and the ticker.
Tap tick(TFT_eSPI& tft);
bool showing(const String& eventId);
bool active();
void stop();

}  // namespace pregame
