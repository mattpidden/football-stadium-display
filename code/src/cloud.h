#pragma once
#include <TFT_eSPI.h>

#include "favs.h"

// The unit's document in Firestore (units/<its own sign-in>), so it can be
// looked after from the Firebase console:
//   name, teams, games, settings   may be edited there or on the unit
//   version, chipId, lastSeen, freeSpace, message   written by the unit
// It looks for edits every quarter of an hour (and when it starts), and saves
// its own changes within seconds, in a task of its own so the screen never
// waits for it. If the same part was changed on both sides, the unit's wins. Teams and games are plain words ("NFL: Chiefs"); the
// unit looks them up, puts them in full, and says in `message` if it couldn't.
//
// Each unit signs in by itself (Firebase's anonymous sign-in) and the rules in
// tools/firestore.rules only let it reach its own document. The Wi-Fi name and
// password are never sent.
namespace cloud {

constexpr size_t MAX_NAME = 20;
String name();
void setName(const String& n);
String chipId();  // the chip's own serial number (its MAC address)

// Call from the main loop: starts a check when one is due, and carries out
// what was changed online.
void tick(TFT_eSPI& tft, Favs& favs);
// Somebody at the unit picked or unpicked a game (picks.cpp calls this).
void gamesChanged();

}  // namespace cloud
