#include "fieldcal.h"

#include "fx.h"
#include "leds.h"
#include "touch.h"
#include "ui.h"

namespace {

using leds::SIDES;
using leds::Side;
constexpr int YARD_LINES_LAST = leds::YARD_LINES - 1;

const char* const NAMES[SIDES] = {"Right side", "Bottom side", "Left side", "Top side"};
// Side colours, on screen (RGB565) and on the strip (0xRRGGBB).
const uint16_t COLORS[SIDES] = {rgb(235, 70, 60), rgb(60, 140, 255), rgb(210, 90, 230),
                                rgb(40, 210, 190)};
const uint32_t LED_COLORS[SIDES] = {0xFF2010, 0x1050FF, 0xC020FF, 0x00FFC0};

// Field diagram.
constexpr int FX = 34, FY = 80, FW = 210, FH = 110, BAR = 10;
Rect sideBar(int s) {
  switch (s) {
    case leds::RIGHT: return Rect{FX + FW, FY - BAR, BAR, FH + 2 * BAR};
    case leds::BOTTOM: return Rect{FX - BAR, FY + FH, FW + 2 * BAR, BAR};
    case leds::LEFT: return Rect{FX - BAR, FY - BAR, BAR, FH + 2 * BAR};
    default: return Rect{FX - BAR, FY - BAR, FW + 2 * BAR, BAR};
  }
}
// Generous tap areas around each bar (the field's middle picks nothing).
Rect sideTap(int s) {
  Rect r = sideBar(s);
  const int G = 18;
  return Rect{(int16_t)(r.x - G), (int16_t)(r.y - G), (int16_t)(r.w + 2 * G), (int16_t)(r.h + 2 * G)};
}

// Right-hand panel.
const Rect B_FIRST{272, 84, 96, 66}, B_LAST{376, 84, 96, 66};
const int STEPS[4] = {-10, -1, 1, 10};
Rect stepRect(int i) { return Rect{(int16_t)(272 + i * 51), 160, 47, 50}; }
const Rect B_SAVE{SCREEN_W - 90, 6, 84, 32};

leds::FieldMap m;
int side = leds::RIGHT;
bool editLast = false;
bool blinkOn = true;

int16_t& current() { return editLast ? m.last[side] : m.first[side]; }

void drawArrow(TFT_eSPI& tft, int s, uint16_t c) {
  // Which way the strip runs along this side (clockwise).
  Rect r = sideBar(s);
  int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
  switch (s) {
    case leds::RIGHT: tft.fillTriangle(cx - 9, cy - 6, cx + 9, cy - 6, cx, cy + 8, c); break;
    case leds::BOTTOM: tft.fillTriangle(cx + 6, cy - 9, cx + 6, cy + 9, cx - 8, cy, c); break;
    case leds::LEFT: tft.fillTriangle(cx - 9, cy + 6, cx + 9, cy + 6, cx, cy - 8, c); break;
    default: tft.fillTriangle(cx - 6, cy - 9, cx - 6, cy + 9, cx + 8, cy, c); break;
  }
}

void drawDiagram(TFT_eSPI& tft) {
  tft.fillRect(0, 46, 262, SCREEN_H - 46, col::bg);
  tft.fillRect(FX, FY, FW, FH, rgb(30, 106, 52));
  for (int i = 1; i < 10; i++) tft.drawFastVLine(FX + FW * i / 10, FY + 4, FH - 8, rgb(70, 140, 90));
  for (int s = 0; s < SIDES; s++) {
    if (s == side) continue;
    Rect r = sideBar(s);
    tft.fillRect(r.x, r.y, r.w, r.h, (COLORS[s] >> 1) & 0x7BEF);  // dimmed
  }
  Rect r = sideBar(side);
  tft.fillRect(r.x - 3, r.y - 3, r.w + 6, r.h + 6, col::gold);
  tft.fillRect(r.x, r.y, r.w, r.h, COLORS[side]);
  for (int s = 0; s < SIDES; s++) drawArrow(tft, s, s == side ? TFT_WHITE : col::muted);
  // Where the strip begins.
  tft.fillCircle(FX + FW + BAR / 2, FY - BAR / 2, 6, TFT_WHITE);
  tft.setTextDatum(BR_DATUM);
  tft.setTextColor(col::muted, col::bg);
  tft.drawString("LED 0 starts here", FX + FW + 14, FY - 18, 2);

  // The four ranges.
  int y = 212;
  tft.setTextDatum(ML_DATUM);
  int used = 0;
  for (int s = 0; s < SIDES; s++) {
    tft.setTextColor(COLORS[s], col::bg);
    String line = String(NAMES[s]) + ":  " + m.first[s] + " - " + m.last[s] + "  (" +
                  (m.last[s] - m.first[s] + 1) + ")";
    tft.drawString(line, 14, y + s * 20, 2);
    used = max<int>(used, m.last[s] + 1);
  }
  tft.setTextColor(col::text, col::bg);
  tft.drawString("Strip length: " + String(used) + " LEDs", 14, y + 84, 2);
}

void valueBox(TFT_eSPI& tft, const Rect& r, const char* label, int v, bool on) {
  tft.fillRoundRect(r.x, r.y, r.w, r.h, 8, on ? col::accent : col::panelHi);
  if (on) tft.drawRoundRect(r.x, r.y, r.w, r.h, 8, TFT_WHITE);
  tft.setTextDatum(TC_DATUM);
  tft.setTextColor(col::text);
  tft.drawString(label, r.x + r.w / 2, r.y + 5, 2);
  fx::bigText(tft, String(v), r.x + r.w / 2, r.y + 42, r.w - 8, TFT_WHITE, 2, TFT_BLACK, 1);
}

void drawPanel(TFT_eSPI& tft) {
  tft.fillRect(262, 46, SCREEN_W - 262, SCREEN_H - 46, col::bg);
  tft.setTextDatum(ML_DATUM);
  tft.setTextColor(COLORS[side], col::bg);
  tft.drawString(NAMES[side], 272, 66, 4);
  valueBox(tft, B_FIRST, "First LED", m.first[side], !editLast);
  valueBox(tft, B_LAST, "Last LED", m.last[side], editLast);
  for (int i = 0; i < 4; i++) {
    String l = (STEPS[i] > 0 ? "+" : "") + String(STEPS[i]);
    drawButton(tft, stepRect(i), l.c_str(), col::panelHi, col::text, 4);
  }
  String help = String("The flashing LED is the ") + (editLast ? "last" : "first") +
                " one of this side. Step it to the corner. Tap a side of the field to switch.";
  drawWrapped(tft, help, 372, 226, 196, 2, 17, 5, col::muted, col::bg);
}

void drawAll(TFT_eSPI& tft) {
  tft.fillScreen(col::bg);
  drawHeader(tft, "Field LEDs", "Back");
  drawButton(tft, B_SAVE, "Save", col::accent, col::text, 2);
  drawDiagram(tft);
  drawPanel(tft);
}

uint32_t scale(uint32_t c, uint8_t level) {
  uint32_t r = (c >> 16 & 0xff) * level / 255, g = (c >> 8 & 0xff) * level / 255,
           b = (c & 0xff) * level / 255;
  return r << 16 | g << 8 | b;
}

void showStrip() {
  static uint32_t px[leds::FIELD_MAX];
  for (int i = 0; i < leds::FIELD_MAX; i++) px[i] = 0x060606;  // not on any side yet
  for (int s = 0; s < SIDES; s++) {
    if (s == side) continue;
    for (int i = max<int>(0, m.first[s]); i <= min<int>(leds::FIELD_MAX - 1, m.last[s]); i++)
      px[i] = scale(LED_COLORS[s], 35);
  }
  for (int i = max<int>(0, m.first[side]); i <= min<int>(leds::FIELD_MAX - 1, m.last[side]); i++)
    px[i] = scale(LED_COLORS[side], 110);
  px[current()] = blinkOn ? 0xB0B0B0 : 0;
  leds::fieldPreview(px);
}

void step(int by) {
  int16_t& v = current();
  v = constrain(v + by, 0, leds::FIELD_MAX - 1);
  // Keep first <= last on this side.
  if (editLast && m.first[side] > v) m.first[side] = v;
  if (!editLast && m.last[side] < v) m.last[side] = v;
}

}  // namespace

void runFieldCalibration(TFT_eSPI& tft) {
  m = leds::fieldMap();
  side = leds::RIGHT;
  editLast = false;
  blinkOn = true;
  drawAll(tft);
  showStrip();

  uint32_t blinkAt = millis();
  for (;;) {
    TouchPoint p;
    if (touchTapped(p)) {
      if (BACK_TAP.contains(p.x, p.y)) break;
      if (B_SAVE.contains(p.x, p.y)) {
        leds::saveFieldMap(m);
        break;
      }
      bool changed = false;
      if (B_FIRST.contains(p.x, p.y)) editLast = false, changed = true;
      else if (B_LAST.contains(p.x, p.y)) editLast = true, changed = true;
      for (int i = 0; i < 4; i++)
        if (stepRect(i).contains(p.x, p.y)) step(STEPS[i]), changed = true;
      for (int s = 0; s < SIDES && !changed; s++)
        if (sideTap(s).contains(p.x, p.y)) {
          side = s, editLast = false, changed = true;
        }
      if (changed) {
        blinkOn = true, blinkAt = millis();
        drawDiagram(tft);
        drawPanel(tft);
        showStrip();
      }
    }
    if (millis() - blinkAt >= 300) {
      blinkAt = millis();
      blinkOn = !blinkOn;
      showStrip();
    }
    delay(5);
  }
  leds::fieldPreviewEnd();
}

// ---------------------------------------------------------------------------
// Yard lines

namespace {

leds::YardMap ym;
int line = 0;      // 0..10: left goal line, 10, 20 ... 50 ... 20, 10, right goal line
int sideline = 0;  // 0 / 1

// Field picture: 120 yards across 456 px.
constexpr int YX = 12, YY = 102, YW = 456, YH = 64;
int yardX(float y) { return YX + (int)(y * YW / 120); }
int lineYard(int k) { return 10 + 10 * k; }
Rect lineTap(int k) {
  return Rect{(int16_t)(yardX(lineYard(k)) - 19), (int16_t)(YY - 6), 38, (int16_t)(YH + 34)};
}
const Rect B_TAB[2] = {{12, 52, 222, 40}, {246, 52, 222, 40}};
const int YSTEPS[4] = {-5, -1, 1, 5};
Rect yStepRect(int i) { return Rect{(int16_t)(150 + i * 58), 240, 52, 52}; }
const Rect B_NEXT{386, 240, 82, 52};
const Rect B_YSAVE{SCREEN_W - 90, 6, 84, 32};

String sidelineName(int s) {
  switch (leds::sidelineSide(s)) {
    case leds::TOP: return "Top sideline";
    case leds::BOTTOM: return "Bottom sideline";
    case leds::LEFT: return "Left sideline";
    default: return "Right sideline";
  }
}

String lineName(int k) {
  if (k == 0) return "Left goal line";
  if (k == YARD_LINES_LAST) return "Right goal line";
  if (k == 5) return "50 yard line";
  int n = 10 * min(k, YARD_LINES_LAST - k);
  return String(k < 5 ? "Left " : "Right ") + n + " yard line";
}

void drawYardField(TFT_eSPI& tft) {
  tft.fillRect(0, YY - 8, SCREEN_W, YH + 40, col::bg);
  const uint16_t GRASS = rgb(30, 106, 52), ENDZONE = rgb(22, 80, 40);
  tft.fillRect(YX, YY, YW, YH, GRASS);
  tft.fillRect(YX, YY, yardX(10) - YX, YH, ENDZONE);
  tft.fillRect(yardX(110), YY, YX + YW - yardX(110), YH, ENDZONE);
  // The sideline being set, highlighted along its edge of the picture.
  bool topEdge = leds::sidelineSide(sideline) == leds::TOP || leds::sidelineSide(sideline) == leds::RIGHT;
  tft.fillRect(YX, topEdge ? YY - 6 : YY + YH, YW, 6, col::gold);
  tft.setTextDatum(TC_DATUM);
  for (int k = 0; k < leds::YARD_LINES; k++) {
    int x = yardX(lineYard(k));
    bool sel = k == line;
    tft.fillRect(x - (sel ? 2 : 1), YY, sel ? 5 : 2, YH, sel ? col::gold : TFT_WHITE);
    int n = 10 * min(k, YARD_LINES_LAST - k);
    String label = k == 0 || k == YARD_LINES_LAST ? String("G") : String(n);
    tft.setTextColor(sel ? col::gold : col::muted, col::bg);
    tft.drawString(label, x, YY + YH + 10, 2);
  }
}

void drawYardPanel(TFT_eSPI& tft) {
  tft.fillRect(0, 194, SCREEN_W, SCREEN_H - 194, col::bg);
  tft.setTextDatum(ML_DATUM);
  tft.setTextColor(col::text, col::bg);
  tft.drawString(lineName(line), 12, 212, 4);
  tft.fillRoundRect(12, 240, 126, 52, 8, col::accent);
  tft.setTextDatum(ML_DATUM);
  tft.setTextColor(TFT_WHITE);
  tft.drawString("LED", 20, 266, 2);
  fx::bigText(tft, String(ym.led[sideline][line]), 90, 266, 80, TFT_WHITE, 2, TFT_BLACK, 1);
  for (int i = 0; i < 4; i++) {
    String l = (YSTEPS[i] > 0 ? "+" : "") + String(YSTEPS[i]);
    drawButton(tft, yStepRect(i), l.c_str(), col::panelHi, col::text, 4);
  }
  drawButton(tft, B_NEXT, "Next", col::panelHi, col::text, 4);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(col::muted, col::bg);
  tft.drawString("Step the flashing LED onto the painted line.", SCREEN_W / 2, 308, 2);
}

void drawYardTabs(TFT_eSPI& tft) {
  for (int s = 0; s < 2; s++)
    drawButton(tft, B_TAB[s], sidelineName(s).c_str(), s == sideline ? col::accent : col::panelHi,
               col::text, 4);
}

void drawYardAll(TFT_eSPI& tft) {
  tft.fillScreen(col::bg);
  drawHeader(tft, "Yard lines", "Back");
  drawButton(tft, B_YSAVE, "Save", col::accent, col::text, 2);
  drawYardTabs(tft);
  drawYardField(tft);
  drawYardPanel(tft);
}

void showYardStrip() {
  static uint32_t px[leds::FIELD_MAX];
  leds::FieldMap fm = leds::fieldMap();
  for (int i = 0; i < leds::FIELD_MAX; i++) px[i] = 0;
  for (int s = 0; s < SIDES; s++)  // the whole outline, faint
    for (int i = max<int>(0, fm.first[s]); i <= min<int>(leds::FIELD_MAX - 1, fm.last[s]); i++)
      px[i] = 0x050505;
  Side here = leds::sidelineSide(sideline);
  for (int i = max<int>(0, fm.first[here]); i <= min<int>(leds::FIELD_MAX - 1, fm.last[here]); i++)
    px[i] = 0x181818;
  // The other lines set on this sideline (goal lines orange), and the same line
  // on the far sideline, to line the two up by eye.
  for (int k = 0; k < leds::YARD_LINES; k++) {
    int i = ym.led[sideline][k];
    if (i >= 0 && i < leds::FIELD_MAX) px[i] = (k == 0 || k == YARD_LINES_LAST) ? 0x501800 : 0x403000;
  }
  int far = ym.led[1 - sideline][line];
  if (far >= 0 && far < leds::FIELD_MAX) px[far] = 0x003040;
  int cur = ym.led[sideline][line];
  if (cur >= 0 && cur < leds::FIELD_MAX) px[cur] = blinkOn ? 0xFFC000 : 0;
  leds::fieldPreview(px);
}

}  // namespace

void runYardCalibration(TFT_eSPI& tft) {
  ym = leds::yardMap();
  line = 0, sideline = 0, blinkOn = true;
  drawYardAll(tft);
  showYardStrip();
  uint32_t blinkAt = millis();
  for (;;) {
    TouchPoint p;
    if (touchTapped(p)) {
      if (BACK_TAP.contains(p.x, p.y)) break;
      if (B_YSAVE.contains(p.x, p.y)) {
        leds::saveYardMap(ym);
        break;
      }
      bool tabs = false, field = false, panel = false;
      for (int s = 0; s < 2; s++)
        if (B_TAB[s].contains(p.x, p.y) && s != sideline) sideline = s, tabs = field = panel = true;
      for (int i = 0; i < 4; i++)
        if (yStepRect(i).contains(p.x, p.y)) {
          int16_t& v = ym.led[sideline][line];
          v = constrain(v + YSTEPS[i], 0, leds::FIELD_MAX - 1);
          panel = true;
        }
      if (B_NEXT.contains(p.x, p.y)) {
        if (line < YARD_LINES_LAST) line++;
        else line = 0, sideline = 1 - sideline, tabs = true;
        field = panel = true;
      }
      for (int k = 0; k < leds::YARD_LINES && !field; k++)
        if (lineTap(k).contains(p.x, p.y)) line = k, field = panel = true;
      if (tabs) drawYardTabs(tft);
      if (field) drawYardField(tft);
      if (panel) drawYardPanel(tft);
      if (tabs || field || panel) blinkOn = true, blinkAt = millis(), showYardStrip();
    }
    if (millis() - blinkAt >= 300) {
      blinkAt = millis();
      blinkOn = !blinkOn;
      showYardStrip();
    }
    delay(5);
  }
  leds::fieldPreviewEnd();
}
