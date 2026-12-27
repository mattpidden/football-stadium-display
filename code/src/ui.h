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
// Card background. Logos are alpha-blended onto exactly this colour when cached.
constexpr uint8_t cardR = 24, cardG = 32, cardB = 46;
constexpr uint16_t card       = rgb(cardR, cardG, cardB);
constexpr uint16_t live       = rgb(225, 45, 45);
constexpr uint16_t gold       = rgb(214, 170, 50);
}  // namespace col

// "e31837" -> RGB565
uint16_t hex565(const char* hex, uint16_t fallback);

struct Rect {
  int16_t x, y, w, h;
  bool contains(int16_t px, int16_t py) const {
    return px >= x && px < x + w && py >= y && py < y + h;
  }
};

void drawButton(TFT_eSPI& tft, const Rect& r, const char* label, uint16_t fill,
                uint16_t fg = col::text, uint8_t font = 2);
// Top bar. With backLabel, a Back/Done button sits at the left (BACK_BTN).
extern const Rect BACK_BTN;
// Where a tap counts as Back/Done: the whole left end of the header bar, not
// just the drawn button (the corner is where resistive touch is least accurate).
extern const Rect BACK_TAP;
// A ticker card: an optional small gold tag over the text, which gets the
// biggest font that fits (wrapped to 2-3 lines).
void drawNewsCard(TFT_eSPI& tft, const Rect& r, const String& tag, const String& text);
void drawHeader(TFT_eSPI& tft, const char* title, const char* backLabel = nullptr);
void drawCentered(TFT_eSPI& tft, const String& s, int16_t y, uint8_t font,
                  uint16_t fg, uint16_t bg);
// Shorten text with ".." so it fits in maxW pixels.
String fitText(TFT_eSPI& tft, const String& s, int16_t maxW, uint8_t font);
// Settings cog centred at (cx, cy), drawn on background bg.
void drawGearIcon(TFT_eSPI& tft, int cx, int cy, uint16_t bg);
// Word-wrapped text centred on cx. Pass fg == bg for a transparent background.
// Returns the number of lines drawn.
int drawWrapped(TFT_eSPI& tft, const String& text, int cx, int y, int maxW, uint8_t font,
                int lineH, int maxLines, uint16_t fg, uint16_t bg);
// Full-screen "please wait": a football, a big 3D stadium-type headline
// ("SETTING THE GAME CLOCK") and a plain line underneath saying what's
// actually happening. Leaves the bottom of the screen (y > 230) free.
void showLoading(TFT_eSPI& tft, const String& title, const String& sub = "");
// Full-screen message with an OK button; blocks until OK is tapped.
void showMessage(TFT_eSPI& tft, const char* title, const String& body,
                 uint16_t titleColor);
