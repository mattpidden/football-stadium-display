#pragma once
#include <TFT_eSPI.h>

// A small spinner in the bottom-right corner while a background download is
// slow (over ~1.5 s), so a stalled screen doesn't look crashed. It's drawn by
// its own task while the main loop waits on the network, over a copy of the
// pixels underneath, which are put back the moment the download is done: the
// screen showing isn't changed.
namespace busy {

void begin(TFT_eSPI& tft);
// Around a blocking download. end() returns once the spinner is gone.
void start();
void end();

}  // namespace busy
