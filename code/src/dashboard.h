#pragma once
#include <TFT_eSPI.h>

#include "favs.h"

enum class DashAction { None, OpenSettings };

// Fetches every favourite's next game, then draws the dashboard.
void dashboardBegin(TFT_eSPI& tft, const Favs& favs);
// Call from loop(): ticks countdowns, refreshes data, handles taps.
DashAction dashboardLoop(TFT_eSPI& tft);
