#include "ui.h"
#include "touch.h"

void drawButton(TFT_eSPI& tft, const Rect& r, const char* label, uint16_t fill,
                uint16_t fg, uint8_t font) {
  tft.fillRoundRect(r.x, r.y, r.w, r.h, 6, fill);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(fg, fill);
  tft.drawString(label, r.x + r.w / 2, r.y + r.h / 2 + 1, font);
}

void drawHeader(TFT_eSPI& tft, const char* title) {
  tft.fillRect(0, 0, SCREEN_W, 44, col::panel);
  tft.setTextDatum(ML_DATUM);
  tft.setTextColor(col::text, col::panel);
  tft.drawString(title, 12, 23, 4);
}

void drawCentered(TFT_eSPI& tft, const String& s, int16_t y, uint8_t font,
                  uint16_t fg, uint16_t bg) {
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(fg, bg);
  tft.drawString(fitText(tft, s, SCREEN_W - 20, font), SCREEN_W / 2, y, font);
}

String fitText(TFT_eSPI& tft, const String& s, int16_t maxW, uint8_t font) {
  if (tft.textWidth(s, font) <= maxW) return s;
  String t = s;
  while (t.length() > 0 && tft.textWidth(t + "..", font) > maxW) {
    t.remove(t.length() - 1);
  }
  return t + "..";
}

void showMessage(TFT_eSPI& tft, const char* title, const String& body,
                 uint16_t titleColor) {
  tft.fillScreen(col::bg);
  drawCentered(tft, title, 110, 4, titleColor, col::bg);
  drawCentered(tft, body, 150, 2, col::muted, col::bg);
  Rect ok{SCREEN_W / 2 - 70, 220, 140, 48};
  drawButton(tft, ok, "OK", col::panelHi, col::text, 4);
  TouchPoint p;
  for (;;) {
    if (touchTapped(p) && ok.contains(p.x, p.y)) return;
    delay(10);
  }
}
