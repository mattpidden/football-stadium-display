#pragma once
#include <Arduino.h>

// The betting line on a game, as ESPN lists it, and the ways we word it.
struct Odds {
  String line;           // "GB -3.5", "EVEN" ("" = no spread listed)
  float homeSpread = 0;  // points given to the home team: -3.5 = favoured by 3.5
  float total = 0;       // over/under (0 = none)
  int homeMl = 0, awayMl = 0;  // moneyline, e.g. -176 / +148 (0 = none)
  bool opened = false;   // the opening line is known
  float openSpread = 0, openTotal = 0;

  bool any() const { return line.length() || total > 0; }
};

namespace odds {

String points(float v);      // "40.5", "3"
String signedPoints(float v);  // "+3.5", "-3", "EVEN"
String moneyline(int v);     // "+148"
String summary(const Odds& o);  // "GB -3.5, over/under 40.5"
// "Opened at GB -2.5, over/under 42.5" ("" if nothing has moved).
String movement(const Odds& o, const String& awayAbbr, const String& homeAbbr);

// How a score stands against the line.
struct Standing {
  int side = 0;        // covering the spread: 1 home, -1 away, 0 dead level
  String team;         // "HOU +3.5" (the side covering), "" when level
  int points = 0;      // scored by both teams
};
Standing standing(const Odds& o, const String& awayAbbr, int away, const String& homeAbbr, int home);
// For the final screen, about the winner: "UPSET! They were +148 underdogs",
// "Covered the 3.5-point spread", or "" (nothing to shout about).
String verdict(const Odds& o, int away, int home);

}  // namespace odds
