#pragma once
#include <TFT_eSPI.h>

namespace wifiui {
// Tries the saved network first; if there is none (or it fails), shows the
// network picker. Returns once connected.
void connectBlocking(TFT_eSPI& tft);
// Shows the network list / password keyboard. Returns true once connected
// to a network. With allowBack, a Back button returns false (reconnecting to
// the saved network if needed).
bool runPicker(TFT_eSPI& tft, bool allowBack = false);
// Deletes the saved SSID + password from flash.
void forget();
}  // namespace wifiui
