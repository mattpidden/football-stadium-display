#pragma once
#include <TFT_eSPI.h>

#include "favs.h"

// First time (no teams yet): walks the user through choosing favourites in
// order (#1 first); "Done" saves.
// From Settings (allowBack, teams already chosen): a "Your teams" list to
// move a team up, remove one or add one. "Save" keeps the changes, "Back"
// leaves without changing anything.
void runFavouritePicker(TFT_eSPI& tft, Favs& favs, bool allowBack = false);
