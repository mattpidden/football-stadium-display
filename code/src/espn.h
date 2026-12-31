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
  uint16_t color = 0;  // RGB565, 0 = not known (only some of ESPN's lists have it)
};

struct Game {
  bool valid = false;
  String eventId;          // ESPN event id, used to follow the game live
  String league;           // "nfl" or "college-football"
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

// ---- game-day reading ----
struct NewsItem {
  String tag;   // small heading, e.g. "INJURY REPORT - MIA" ("" for none)
  String text;
};
// For the game-day ticker: ESPN's preview headline, the betting line, its win
// predictor, both teams' last 5 games, injuries (NFL only) and recent news
// headlines about either team. A few requests (~0.5 MB streamed, filtered).
bool fetchGameNews(const Game& g, std::vector<NewsItem>& out);
// Up to 4 recent headlines about one team (the last 3 weeks): draft picks,
// signings, transfers, coaching news. Appended to `out`, tagged "ABBR NEWS".
// Only team.id, abbr and name are used.
bool fetchTeamNews(const String& league, const Side& team, std::vector<NewsItem>& out);

// ---- picked games ----
// One game's latest status, score and details (/scoreboard/{eventId}).
bool fetchEvent(const String& league, const String& eventId, Game& out);
// Every game on one day ("20261227", US time), sorted by kickoff. College is
// FBS only. Games that are already over are left out.
bool fetchDayGames(const String& league, const String& yyyymmdd, std::vector<Game>& out);

// ---- live game (polled every ~10 s from /scoreboard/{eventId}, ~9 KB) ----
struct LiveTeam {
  String id, abbr, name, logo, record;
  uint16_t color = 0, alt = 0xFFFF;  // primary / alternate colour (RGB565)
  int score = 0;
  int timeouts = -1;                 // -1 = unknown
  int rank = 0;
  std::vector<int> lines;            // points per quarter
};

struct Leader {
  String stat, athlete, value, teamId;  // e.g. "PASSING", "B. Purdy", "14/19, 182 YDS"
};

struct LiveData {
  bool ok = false;
  String eventId, league;
  String state = "pre";   // "pre", "in", "post"
  String statusName;      // e.g. STATUS_IN_PROGRESS, STATUS_HALFTIME, STATUS_END_PERIOD
  String detail, clock;   // "10:54 - 1st", "10:54"
  int period = 0;
  String label, tv, venue, city, region;
  LiveTeam home, away;

  // Situation (only present while the game is live)
  bool hasSit = false;
  int down = 0, distance = 0;
  int yardLine = -1;      // 0-100, measured from the HOME team's goal line
  String possession;      // team id with the ball
  String downDist;        // "3rd & 6 at LAC 40"
  bool redZone = false;
  String lastPlayId, lastPlayType, lastPlayText, lastPlayTeam;
  float homeWinPct = -1;  // 0-1, -1 if unknown

  Leader leaders[3];
  int leaderCount = 0;
};

struct StatLine {
  String label, away, home;
};

bool fetchLive(const String& league, const String& eventId, LiveData& out);
// First-half / full-game team stats from /summary (big, so only fetched at
// halftime and full time; everything but a few team stats is discarded).
bool fetchTeamStats(const LiveData& d, std::vector<StatLine>& out);

// When a play happened in real time (ESPN's core API, ~2 KB per play). ESPN
// only updates the game clock when a play is logged, so this is what lets us
// run the clock between plays.
struct PlayTiming {
  time_t wallclock = 0;  // UTC
  int clockSecs = -1;    // game clock at the end of the play
  int period = 0;
};
bool fetchPlayTiming(const String& league, const String& eventId, const String& playId,
                     PlayTiming& out);

// Team timeouts called so far in a game (ESPN's core API play list, filtered
// down to a few fields per play). ESPN's own timeouts-left numbers aren't kept
// up to date for college games, so we count them ourselves.
struct TimeoutPlay {
  String id, teamId;  // teamId as ESPN tags it, which is sometimes the wrong team
  String text;        // "Timeout Tennessee, clock 06:55": names the right one
  int period = 0;
};
bool fetchTimeoutPlays(const String& league, const String& eventId, std::vector<TimeoutPlay>& out);
