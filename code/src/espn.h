#pragma once
#include <Arduino.h>

#include <vector>

#include "favs.h"

// ---- team lists for the picker ----
struct TeamEntry {
  String id, abbr, name;
};
struct TeamGroup {
  String name;  // e.g. "AFC East"
  std::vector<TeamEntry> teams;
};
struct Conference {
  int id;  // ESPN group id
  const char* name;
};
extern const Conference FBS_CONFERENCES[];
extern const int FBS_CONFERENCE_COUNT;

bool fetchNflDivisions(std::vector<TeamGroup>& out);                // ~160 KB streamed
bool fetchConferenceTeams(int confId, std::vector<TeamEntry>& out);  // ~300 KB streamed

// ---- next game for a favourite ----
struct Side {
  String id, abbr, name, logo, score;
  int rank = 0;  // college poll rank, 0 = unranked
};

struct Game {
  bool valid = false;
  time_t start = 0;        // kickoff, UTC
  bool timeValid = true;   // false = date known, time TBD
  String state;            // "pre", "in", "post"
  String detail;           // "Q3 4:21", "Final", ...
  String label;            // "Week 15", "CFP Quarterfinal - Rose Bowl", ...
  String tv, venue;
  bool neutral = false;
  Side home, away;
};

struct FavData {
  bool loaded = false;     // at least one successful fetch
  Game game;
  uint16_t color = 0;      // team colour (RGB565)
  String teamLogo;         // this team's own logo URL (team favourites)
  String record;           // e.g. "9-4"
  String message;          // shown when there's no game
  uint32_t nextFetchMs = 0;
};

bool fetchFavData(const Fav& fav, FavData& out);
