#pragma once
#include <TFT_eSPI.h>

#include "favs.h"

// Sets the time zone from flash and starts NTP.
void applyTimezone();
// Lets the user choose their time zone; saves and applies it.
// With allowBack, a Back button leaves it unchanged.
void runTimezonePicker(TFT_eSPI& tft, bool allowBack = false);
// Settings menu (opened from the gear icon). Returns when the user is done.
void runSettings(TFT_eSPI& tft, Favs& favs);
