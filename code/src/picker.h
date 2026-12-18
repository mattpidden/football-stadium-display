#pragma once
#include <TFT_eSPI.h>

#include "favs.h"

// Walks the user through choosing favourites in order (#1 first). Keeps any
// existing picks so you can add more; "Start over" clears them. "Done" saves.
// With allowBack, a Back button leaves without changing anything.
void runFavouritePicker(TFT_eSPI& tft, Favs& favs, bool allowBack = false);
