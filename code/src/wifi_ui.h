#pragma once
#include <TFT_eSPI.h>

namespace wifiui {
// Tries the saved network first; if there is none (or it fails), shows the
// network picker. Returns once connected.
void connectBlocking(TFT_eSPI& tft);
// Shows the network list / password keyboard. Returns once connected.
void runPicker(TFT_eSPI& tft);
// Deletes the saved SSID + password from flash.
void forget();
}  // namespace wifiui
