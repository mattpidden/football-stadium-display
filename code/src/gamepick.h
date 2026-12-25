#pragma once
#include <TFT_eSPI.h>

// Picking individual games to show (see picks.h).
namespace gamepick {

// "My games": the picked games with Remove buttons, and "+ Add games", which
// opens the day's schedule (College / NFL, today and the next 6 days).
// Adding a game that overlaps a favourite's or another picked game asks
// which should be shown when both are on.
void runMyGames(TFT_eSPI& tft);

}  // namespace gamepick
