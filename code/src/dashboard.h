#pragma once
#include <TFT_eSPI.h>

#include <vector>

#include "espn.h"
#include "favs.h"

enum class DashAction { None, OpenSettings };

// Fetches every favourite's next game, then draws the dashboard.
void dashboardBegin(TFT_eSPI& tft, const Favs& favs);
// Back from Settings after the teams changed (or the logo cache was
// cleared): keeps every favourite that's still there, fetches only new ones.
void dashboardReload(TFT_eSPI& tft, const Favs& favs);
// Back from Settings with nothing to reload: redraw whatever was showing
// (dashboard, game day or live game) from the data already loaded.
void dashboardResume(TFT_eSPI& tft);
// Back online after Wi-Fi was down: fetch everything again (one per pass).
void dashboardRefreshAll();
// No favourite playing, and none kicking off within the game-day window
// (3 hours): a good time for an update.
bool dashboardQuiet();
// Call from loop(): ticks countdowns, refreshes data, handles taps.
DashAction dashboardLoop(TFT_eSPI& tft);

// Favourites' current games (for picked-game clash checks).
struct FavGame {
  String name;
  Game game;
};
std::vector<FavGame> dashboardFavGames();
