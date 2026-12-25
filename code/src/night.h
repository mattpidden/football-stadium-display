#pragma once
#include <TFT_eSPI.h>

// Night mode: overnight, when no game is on or coming up, the stadium LEDs go
// off (or a faint glow) and the screen dims. Games during those hours show
// as normal. A tap wakes the screen for a couple of minutes.
namespace night {

enum class Screen : uint8_t { Normal, Dim, Off };

struct Settings {
  bool on = true;
  uint8_t from = 23, to = 6;  // local hours: 11 PM to 6 AM
  bool faint = false;         // LEDs: false = off, true = a faint glow
  Screen screen = Screen::Dim;
};
Settings load();
void save(const Settings& s);

// After tft.init(): drives the backlight with PWM so it can dim.
void begin();
// Called from the dashboard loop. `quiet` = no game on or coming up.
void update(bool quiet);
// A tap on the dashboard: if the screen was dimmed, brightens it and returns
// true (the tap is used up waking it).
bool wakeTap();
// Back from Settings: keep the screen bright for a couple of minutes more.
void poke();

// "11 PM"
String hourLabel(int h);
// The Settings screen.
void runSettings(TFT_eSPI& tft);

}  // namespace night
