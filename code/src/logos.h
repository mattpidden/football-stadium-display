#pragma once
#include <TFT_eSPI.h>

// Team logos come from ESPN's image resizer as small PNGs (~2-6 KB). Each is
// decoded once, alpha-blended onto the card colour, and cached in LittleFS as
// raw RGB565, so drawing later is just a file read.

void logosBegin();  // mount LittleFS (formats it on first boot)
// Download + cache if needed. `href` is the 500px logo URL from ESPN.
// onBg: blended onto the screen background (col::bg) instead of the card
// colour, for logos drawn straight on the background (cached separately).
bool ensureLogo(const String& href, int size, bool onBg = false);
// Draw a cached logo centred in a size x size box at (x, y). If it isn't
// cached, draws a placeholder tile with `fallback` text instead.
void drawLogo(TFT_eSPI& tft, const String& href, int x, int y, int size,
              const String& fallback, bool onBg = false);
// Forgets one picture (player photos: only wanted once, and there are many).
void dropLogo(const String& href, int size);
void clearLogoCache();
int logosFreeKb();  // space left for pictures

// There's room for the pictures of about 35 teams. When a new one doesn't fit,
// those that haven't been shown for longest make way. So that seldom happens
// during a game, call this from the main loop: once a night, when it's
// `quiet` (no game on or coming up), it clears out old pictures.
void logosNightly(bool quiet);
