#pragma once

// Working memory (RAM) check. The display normally has ~200 KB free, and a
// download needs ~45 KB. If it ever runs low and stays low, the board restarts
// cleanly, which takes a few seconds and loses no settings, instead of
// freezing or crashing later at a worse moment.
namespace memguard {

void begin();
// Call from the main loop. `quiet` = no game on or coming up.
void tick(bool quiet);

}  // namespace memguard
