#pragma once
#include <TFT_eSPI.h>

struct TouchPoint {
  int16_t x, y;
};

// Loads saved calibration, or runs calibration on first boot.
// Hold a finger on the screen while powering on to force recalibration.
void touchBegin(TFT_eSPI& tft);
void touchCalibrate(TFT_eSPI& tft);
// Returns true once per tap (on finger down), with screen coordinates.
bool touchTapped(TouchPoint& p);
