#include "console.h"

namespace {
TFT_eSPI* gTft = nullptr;
String buf;
bool tapPending = false, demoPending = false;
int16_t tapX = 0, tapY = 0;
int demoScene = 0;

void dumpScreen() {
  int w = gTft->width(), h = gTft->height();
  static uint16_t line[480];
  Serial.printf("\nSHOT %d %d\n", w, h);
  for (int y = 0; y < h; y++) {
    gTft->readRect(0, y, w, 1, line);
    for (int x = 0; x < w;) {
      uint16_t c = line[x];
      int n = 1;
      while (x + n < w && line[x + n] == c && n < 255) n++;
      uint8_t run[3] = {(uint8_t)n, (uint8_t)(c >> 8), (uint8_t)(c & 0xFF)};
      Serial.write(run, 3);
      x += n;
    }
  }
  Serial.print("\nEND\n");
}

void handle(const String& cmd) {
  if (cmd == "shot") {
    dumpScreen();
  } else if (cmd.startsWith("tap ")) {
    int x = 0, y = 0;
    if (sscanf(cmd.c_str() + 4, "%d %d", &x, &y) == 2) {
      tapX = x, tapY = y, tapPending = true;
    }
  } else if (cmd.startsWith("demo ")) {
    demoScene = cmd.substring(5).toInt();
    demoPending = true;
  }
}
}  // namespace

void consoleBegin(TFT_eSPI& tft) { gTft = &tft; }

void consolePoll() {
  if (!gTft) return;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') {
      buf.trim();
      if (buf.length()) handle(buf);
      buf = "";
    } else if (buf.length() < 40) {
      buf += c;
    }
  }
}

bool consoleTakeTap(int16_t& x, int16_t& y) {
  if (!tapPending) return false;
  tapPending = false;
  x = tapX, y = tapY;
  return true;
}

bool consoleTakeDemo(int& scene) {
  if (!demoPending) return false;
  demoPending = false;
  scene = demoScene;
  return true;
}
