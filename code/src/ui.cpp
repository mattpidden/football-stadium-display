#include "ui.h"

#include "fx.h"
#include "touch.h"

void drawButton(TFT_eSPI& tft, const Rect& r, const char* label, uint16_t fill,
                uint16_t fg, uint8_t font) {
  tft.fillRoundRect(r.x, r.y, r.w, r.h, 6, fill);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(fg, fill);
  tft.drawString(label, r.x + r.w / 2, r.y + r.h / 2 + 1, font);
}

const Rect BACK_BTN{6, 6, 78, 32};
const Rect BACK_TAP{0, 0, 94, 46};

void drawHeader(TFT_eSPI& tft, const char* title, const char* backLabel) {
  tft.fillRect(0, 0, SCREEN_W, 44, col::panel);
  int x = 12;
  if (backLabel) {
    drawButton(tft, BACK_BTN, backLabel, col::panelHi);
    x = 96;
  }
  tft.setTextDatum(ML_DATUM);
  tft.setTextColor(col::text, col::panel);
  tft.drawString(fitText(tft, title, SCREEN_W - x - 12, 4), x, 23, 4);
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

void showLoading(TFT_eSPI& tft, const String& title, const String& sub) {
  tft.fillScreen(col::bg);
  // Football
  const int bx = SCREEN_W / 2, by = 74;
  tft.fillEllipse(bx + 3, by + 3, 26, 16, TFT_BLACK);
  tft.fillEllipse(bx, by, 26, 16, rgb(150, 85, 40));
  tft.drawFastHLine(bx - 12, by, 24, TFT_WHITE);
  for (int i = -2; i <= 2; i++) tft.drawFastVLine(bx + i * 5, by - 3, 7, TFT_WHITE);
  for (int sx : {-1, 1}) tft.fillRect(bx + sx * 19 - 1, by - 8, 3, 16, TFT_WHITE);  // stripes
  String t = title;
  t.toUpperCase();
  fx::bigText(tft, t, SCREEN_W / 2, 140, SCREEN_W - 30, TFT_WHITE, 3, col::accent, 1);
  if (sub.length()) drawCentered(tft, fitText(tft, sub, SCREEN_W - 30, 4), 192, 4, col::muted, col::bg);
}

uint16_t hex565(const char* hex, uint16_t fallback) {
  if (!hex || strlen(hex) != 6) return fallback;
  uint32_t v = strtoul(hex, nullptr, 16);
  return rgb((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF);
}

void drawGearIcon(TFT_eSPI& tft, int cx, int cy, uint16_t bg) {
  for (int k = 0; k < 8; k++) {
    float a = k * PI / 4;
    tft.fillCircle(cx + cos(a) * 8, cy + sin(a) * 8, 3, col::muted);
  }
  tft.fillCircle(cx, cy, 7, col::muted);
  tft.fillCircle(cx, cy, 3, bg);
}

int drawWrapped(TFT_eSPI& tft, const String& text, int cx, int y, int maxW, uint8_t font,
                int lineH, int maxLines, uint16_t fg, uint16_t bg) {
  tft.setTextDatum(TC_DATUM);
  tft.setTextColor(fg, bg);
  String rest = text;
  rest.trim();
  int lines = 0;
  while (rest.length() && lines < maxLines) {
    String line;
    if (tft.textWidth(rest, font) <= maxW) {
      line = rest;
      rest = "";
    } else {
      // Longest prefix that fits, broken at a space.
      int cut = -1;
      for (int i = 1; i < (int)rest.length(); i++) {
        if (rest[i] == ' ' && tft.textWidth(rest.substring(0, i), font) <= maxW) cut = i;
      }
      if (cut < 0 || lines == maxLines - 1) {
        line = fitText(tft, rest, maxW, font);
        rest = "";
      } else {
        line = rest.substring(0, cut);
        rest = rest.substring(cut + 1);
      }
    }
    tft.drawString(line, cx, y + lines * lineH, font);
    lines++;
  }
  return lines;
}

// ---- news card (game-day and off-season tickers) ----
namespace {
// How many lines drawWrapped would need (same rule: break at spaces).
int wrapLines(TFT_eSPI& tft, const String& text, int maxW, uint8_t font) {
  String rest = text;
  int lines = 0;
  while (rest.length()) {
    lines++;
    if (tft.textWidth(rest, font) <= maxW) break;
    int cut = -1;
    for (int i = 1; i < (int)rest.length(); i++) {
      if (rest[i] == ' ' && tft.textWidth(rest.substring(0, i), font) <= maxW) cut = i;
    }
    if (cut < 0) break;
    rest = rest.substring(cut + 1);
  }
  return lines;
}

}  // namespace

void drawNewsCard(TFT_eSPI& tft, const Rect& r, const String& tag, const String& s) {
  tft.fillRoundRect(r.x, r.y, r.w, r.h, 10, col::card);
  const int maxW = r.w - 24, cx = r.x + r.w / 2, cy = r.y + r.h / 2;
  if (tag.length()) {
    // Small gold heading, then one big line or two small ones underneath.
    tft.setTextDatum(TC_DATUM);
    tft.setTextColor(col::gold, col::card);
    tft.drawString(tag, cx, r.y + 6, 2);
    const int top = r.y + 24, h = r.h - 26;
    if (wrapLines(tft, s, maxW, 4) == 1) {
      drawWrapped(tft, s, cx, top + h / 2 - 13, maxW, 4, 26, 1, col::text, col::card);
    } else {
      int n = min(wrapLines(tft, s, maxW, 2), 2);
      drawWrapped(tft, s, cx, top + h / 2 - n * 9, maxW, 2, 18, 2, col::text, col::card);
    }
    return;
  }
  // Big font if it fits on two lines, else the small one.
  int n = wrapLines(tft, s, maxW, 4);
  if (n <= 2) {
    drawWrapped(tft, s, cx, cy - n * 13, maxW, 4, 26, 2, col::text, col::card);
  } else {
    n = min(wrapLines(tft, s, maxW, 2), 3);
    drawWrapped(tft, s, cx, cy - n * 9, maxW, 2, 18, 3, col::text, col::card);
  }
}

