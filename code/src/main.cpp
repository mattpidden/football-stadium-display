#include <Arduino.h>
#include <TFT_eSPI.h>
#include <WiFi.h>

#include "touch.h"
#include "ui.h"
#include "wifi_ui.h"

TFT_eSPI tft;

const Rect btnChange{12, 256, 148, 50};
const Rect btnForget{166, 256, 148, 50};
const Rect btnRecal{320, 256, 148, 50};

void drawStatus() {
  tft.fillRect(0, 150, SCREEN_W, 90, col::bg);
  bool up = WiFi.isConnected();
  drawCentered(tft, up ? "Connected" : "Reconnecting...", 70, 4,
               up ? col::accent : col::danger, col::bg);
  drawCentered(tft, WiFi.SSID(), 110, 4, col::text, col::bg);
  if (up) {
    drawCentered(tft, "IP " + WiFi.localIP().toString(), 165, 2, col::muted, col::bg);
    drawCentered(tft, "Signal " + String(WiFi.RSSI()) + " dBm", 190, 2, col::muted, col::bg);
  }
}

void drawHome() {
  tft.fillScreen(col::bg);
  drawHeader(tft, "Wi-Fi");
  drawStatus();
  drawButton(tft, btnChange, "Change network", col::panelHi);
  drawButton(tft, btnForget, "Forget network", col::panelHi);
  drawButton(tft, btnRecal, "Calibrate touch", col::panelHi);
}

void setup() {
  Serial.begin(115200);
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, TFT_BACKLIGHT_ON);

  tft.init();
  tft.setRotation(1);  // landscape, 480x320
  tft.fillScreen(col::bg);

  touchBegin(tft);
  wifiui::connectBlocking(tft);
  Serial.printf("Connected to %s, IP %s\n", WiFi.SSID().c_str(),
                WiFi.localIP().toString().c_str());
  drawHome();
}

void loop() {
  static uint32_t lastRefresh = 0;
  if (millis() - lastRefresh > 3000) {
    lastRefresh = millis();
    drawStatus();
  }

  TouchPoint p;
  if (touchTapped(p)) {
    if (btnChange.contains(p.x, p.y)) {
      wifiui::runPicker(tft);
      drawHome();
    } else if (btnForget.contains(p.x, p.y)) {
      wifiui::forget();
      WiFi.disconnect();
      showMessage(tft, "Network forgotten", "The saved password has been deleted.", col::text);
      wifiui::runPicker(tft);
      drawHome();
    } else if (btnRecal.contains(p.x, p.y)) {
      touchCalibrate(tft);
      drawHome();
    }
  }
  delay(10);
}
