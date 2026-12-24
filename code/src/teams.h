#pragma once
#include <Arduino.h>

// Team "lore": chants, traditions and legends that turn into easter eggs on
// the live and game-day screens. Only a few teams for now; matched by league
// + ESPN team id (abbreviations clash: both Houstons are "HOU").
namespace teams {

enum class TdChant { None, SpellOut, CallResponse, Shout };

struct Lore {
  const char* league;  // "nfl" / "college-football"
  const char* id;      // ESPN team id
  const char* name;    // "MIAMI"

  // Game-day ticker: rotates under the countdown before kickoff.
  const char* const* facts;
  int factCount;

  // After the TOUCHDOWN! graphic:
  //  SpellOut:     chantA's letters slam in one by one, then chantB.
  //  CallResponse: chantA / chantB, three times.
  //  Shout:        chantA, flashing on the team colour ("BATTLE RED!").
  TdChant tdChant;
  const char* chantA;
  const char* chantB;

  bool firstDownCall;     // "AND THAT'S GOOD FOR ANOTHER <NAME> FIRST DOWN!"
  bool darkSideThirdDown; // ominous march on the opponent's 3rd downs
  const char* fourthQuarter;  // four fingers up; lines split by '|', or null
  bool turnoverChain;     // gold chain for takeaways
  bool pushUps;           // the mascot does push-ups after scores
  const char* mascot;     // for pushUps
  const char* winLine;    // victory / roundup line, or null
  // Defensive stops (takeaways, 4th-down stops, and for bulls also sacks):
  bool pawSign;           // the Cougar paw hand sign, "PAWS UP!"
  bool bullsOnParade;     // bulls marching across, "BULLS ON PARADE!"
  const char* kickoffLine;  // replaces "KICKOFF!" on the welcome, home games only
};

// The team's lore, or nullptr if we don't have any.
const Lore* find(const String& league, const String& id);

}  // namespace teams
