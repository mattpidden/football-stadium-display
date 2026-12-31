#pragma once
// The real FastLED colour maths, but show() hands the strips to the window.
#include "fastled_mac.h"
#include_next <FastLED.h>
void simShowStrip(int pin, const CRGB* px, int n, uint8_t brightness);
class SimLeds {
 public:
  template <template <uint8_t, EOrder> class CHIP, uint8_t PIN, EOrder ORDER>
  void addLeds(CRGB* px, int n) { strips[count++] = {PIN, px, n}; }
  void setMaxPowerInVoltsAndMilliamps(uint8_t v, uint32_t ma) { maxMw = v * ma; }
  void show() {
    uint32_t mw = 0;
    for (int i = 0; i < count; i++) mw += calculate_unscaled_power_mW(strips[i].px, strips[i].n);
    uint8_t b = maxMw && mw > maxMw ? (uint8_t)(255ull * maxMw / mw) : 255;
    for (int i = 0; i < count; i++) simShowStrip(strips[i].pin, strips[i].px, strips[i].n, b);
  }

 private:
  struct Strip { int pin; const CRGB* px; int n; } strips[4];
  int count = 0;
  uint32_t maxMw = 0;
};
extern SimLeds simLeds;
#define FastLED simLeds
