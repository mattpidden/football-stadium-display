#pragma once
#include <TFT_eSPI.h>

// Settings > Field LEDs: set which LEDs of the field strip are on each side of
// the field. The LED being set flashes on the strip so it can be found by eye.
void runFieldCalibration(TFT_eSPI& tft);

// Settings > Yard lines: for each sideline, which LED sits on each painted
// goal line and 10-yard line. The LED being set flashes on the strip.
void runYardCalibration(TFT_eSPI& tft);
