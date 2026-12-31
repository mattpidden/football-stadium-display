#pragma once
#include <TFT_eSPI.h>

#include "espn.h"

// From the scheduled kickoff time until the ball is actually kicked (about 3
// minutes later in the NFL, 6 in college, sometimes 20): the trip to the
// stadium, the welcome and the national anthem, then cards about the stadium,
// the weather and the teams. The live view takes over at the first play.
namespace kickoff {

enum class Tap { None, Settings, Other };

// Downloads what the show needs, shortly before it starts. Does nothing if
// that's been done for this game. Takes a few seconds.
void prepare(const Game& g);
// Plays the opening (once per game, and not if we're well past the kickoff
// time), then puts up the first card. A tap skips to the next part.
void begin(TFT_eSPI& tft, const Game& g);
// Call often: turns the cards. poll: also keep asking ESPN if it's started.
Tap tick(TFT_eSPI& tft, bool poll);
void redraw(TFT_eSPI& tft);
bool showing(const String& eventId);
bool active();
// ESPN says it's under way.
bool started();
// This game's opening has been played, so it only needs "KICKOFF!".
bool opened(const String& eventId);
// True if this update still means waiting: not begun, or delayed before the
// first play. Shows the delay on screen.
bool stillWaiting(const LiveData& d);
void stop();    // off the screen; everything's kept in case it comes back
void finish();  // done with this game

// For the preview screens: just the map, or the whole show for this game with
// a tap to move on.
void preview(TFT_eSPI& tft, const Game& g, bool mapOnly);

}  // namespace kickoff
