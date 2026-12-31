#pragma once
#include <TFT_eSPI.h>

// Picking individual games to show (see picks.h).
namespace gamepick {

// "Add a game": every NFL and college game for today and the next 2 days.
// Tapping one picks it, tapping it again unpicks it, and Done goes back.
// Picking a game that overlaps a favourite's or another picked game asks
// which should be shown when both are on.
void run(TFT_eSPI& tft);

}  // namespace gamepick
