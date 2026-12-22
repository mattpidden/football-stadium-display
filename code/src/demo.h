#pragma once
#include <TFT_eSPI.h>

// Preview of the live-game screens and animations with made-up game data, so
// they can be checked and tweaked without waiting for a real game.
// Open from Settings > Preview, or over serial: "demo N" (tools/screen.py).

extern const int PREVIEW_SCENE_COUNT;
void runPreviewMenu(TFT_eSPI& tft);
// Plays one scene, then holds its last screen until tapped.
void runPreviewScene(TFT_eSPI& tft, int scene);
