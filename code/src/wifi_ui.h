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
// The on-screen keyboard, for any short text. False if they tapped Cancel.
bool editText(TFT_eSPI& tft, const String& title, const char* placeholder, size_t maxLen, String& text);
// Deletes the saved SSID + password from flash.
void forget();
// Call often: if Wi-Fi has been down for a while, asks it to reconnect (the
// ESP32's own auto-reconnect sometimes gives up, e.g. after a router reboot).
void keepAlive();
// How long Wi-Fi has been down, in ms (0 = connected).
uint32_t offlineMs();
// A small "NO WI-FI" badge in the bottom-left corner.
void drawOfflineBadge(TFT_eSPI& tft);

}  // namespace wifiui
