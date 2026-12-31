#pragma once
#include <stdint.h>
#include <string>
// Shared between the pretend hardware and the window.
namespace sim {

constexpr int W = 480, H = 320;  // the screen, landscape

struct Led { uint8_t r, g, b; };

extern std::string dataDir;  // where settings and logos are kept
void initData(const char* dir);  // also gives a new unit its touch calibration
void eraseData();                // factory reset (then restart)
void restart();

// Screen: 480x320 RGBX, the way up it sits in the case. Returns a counter that
// changes whenever something was drawn.
uint32_t copyScreen(uint32_t* rgbx);
uint8_t backlight();  // 0-255

// Touch: a finger down at x, y on the glass / lifted.
void touchDown(int x, int y);
void touchUp();

// LED strips, after FastLED's power limit. pin 32 = field, 25 = stand.
int copyStrip(int pin, Led* out, int max);

void setWifi(bool on);  // false: the router is "off"
bool wifiOn();

void serialInput(const std::string& line);  // as if typed on the serial port
}  // namespace sim
