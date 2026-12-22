#pragma once
#include <Arduino.h>
#include <TFT_eSPI.h>

// Tiny serial command console for development (115200 baud, one command per
// line). Used by tools/screen.py:
//   shot          dump the screen (RGB565, run-length encoded)
//   tap X Y       simulate a tap at screen coordinates
//   demo N        play preview scene N (see demo.cpp)
void consoleBegin(TFT_eSPI& tft);
void consolePoll();  // called from touchTapped(), so it runs in every screen
bool consoleTakeTap(int16_t& x, int16_t& y);
bool consoleTakeDemo(int& scene);
