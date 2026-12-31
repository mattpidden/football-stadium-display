#pragma once
#include <Arduino.h>

#include <vector>

#include "espn.h"

// Picked games: individual games chosen from the day's schedule (any teams),
// shown live like a favourite's game. Saved in NVS; a game is dropped by
// itself once it's over.
namespace picks {

constexpr int MAX_PICKS = 10;

struct Entry {
  // Saved
  String league;     // "nfl" or "college-football"
  String eventId;
  String away, home;  // abbreviations, for showing before the first fetch
  time_t start = 0;
  // If this game and a favourite's are on at the same time, show this one.
  bool aboveFavs = false;
  // Not saved: the latest from ESPN.
  Game game;
  bool loaded = false;
  uint32_t nextFetchMs = 0;

  // The game to show: ESPN's latest, or just what was saved.
  Game view() const;
  String matchup() const { return away + (loaded && game.neutral ? " vs " : " @ ") + home; }
};

// In priority order (among picked games, earlier wins a clash).
std::vector<Entry>& all();
void load();
void save();
bool contains(const String& eventId);
int indexOf(const String& eventId);
// Adds at position `at` (clamped), returns false if full or already there.
bool add(const Game& g, bool aboveFavs, int at);
// byUser: the person removed it (rather than it ending by itself).
void remove(int i, bool byUser = true);
// A whole new list, in order (changed online).
void replace(const std::vector<Entry>& list);
// Event ids removed by the person since the last call (so the live view can
// stop following one of them).
std::vector<String> takeRemoved();

}  // namespace picks
