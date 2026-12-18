#pragma once
#include <TFT_eSPI.h>

// Screen size in landscape (rotation 1)
constexpr int16_t SCREEN_W = 480;
constexpr int16_t SCREEN_H = 320;

constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

namespace col {
constexpr uint16_t bg         = rgb(12, 18, 28);
constexpr uint16_t panel      = rgb(28, 38, 54);
constexpr uint16_t panelHi    = rgb(52, 66, 90);
constexpr uint16_t text       = rgb(235, 240, 245);
constexpr uint16_t muted      = rgb(140, 152, 170);
constexpr uint16_t accent     = rgb(34, 170, 90);
constexpr uint16_t danger     = rgb(210, 60, 60);
constexpr uint16_t key        = rgb(58, 68, 88);
constexpr uint16_t keySpecial = rgb(38, 46, 62);
constexpr uint16_t keyPressed = rgb(120, 135, 160);
}  // namespace col

struct Rect {
  int16_t x, y, w, h;
  bool contains(int16_t px, int16_t py) const {
    return px >= x && px < x + w && py >= y && py < y + h;
  }
};

void drawButton(TFT_eSPI& tft, const Rect& r, const char* label, uint16_t fill,
                uint16_t fg = col::text, uint8_t font = 2);
void drawHeader(TFT_eSPI& tft, const char* title);
void drawCentered(TFT_eSPI& tft, const String& s, int16_t y, uint8_t font,
                  uint16_t fg, uint16_t bg);
// Shorten text with ".." so it fits in maxW pixels.
String fitText(TFT_eSPI& tft, const String& s, int16_t maxW, uint8_t font);
// Full-screen message with an OK button; blocks until OK is tapped.
void showMessage(TFT_eSPI& tft, const char* title, const String& body,
                 uint16_t titleColor);
