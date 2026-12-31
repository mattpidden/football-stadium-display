#pragma once
#include <TFT_eSPI.h>

#include <initializer_list>

#include "espn.h"
#include "teams.h"

// Full-screen animations. All are blocking (a few seconds) and can be cut
// short by tapping the screen. The caller redraws its screen afterwards.
namespace fx {

enum class ScoreKind {
  Touchdown,
  PickSix,
  ScoopAndScore,
  ReturnTouchdown,
  FieldGoal,
  ExtraPoint,
  TwoPoint,
  Safety,
  Other,
};

// Celebration in the scoring team's colours. Touchdowns get the ball-run
// graphic; with team lore, the team's chant follows (e.g. C-A-N-E-S).
void score(TFT_eSPI& tft, ScoreKind kind, const LiveData& d, bool homeScored,
           const teams::Lore* lore = nullptr);
// A band across the middle of the screen, e.g. "TWO-MINUTE WARNING".
// shake = a hard hit (sack, fumble, block): the text shudders in.
void banner(TFT_eSPI& tft, const String& text, uint16_t color, bool shake = false);
// Interception (pass picked off mid-flight) or fumble recovery by `home`'s
// defence. Teams with a turnover chain get the chain.
void takeaway(TFT_eSPI& tft, const LiveData& d, bool home, bool interception,
              const teams::Lore* lore);
// Failed 4th down: the ball slides up to the line to gain and stops just
// short. "SHORT!" + "TURNOVER ON DOWNS" in the defence's colours.
void turnoverOnDowns(TFT_eSPI& tft, const LiveData& d, bool defenceHome);
// "AND THAT'S GOOD FOR ANOTHER MIAMI FIRST DOWN!" with arrows pointing the
// way the offence is going.
void firstDown(TFT_eSPI& tft, const LiveData& d, bool home, const teams::Lore& lore);
// Ominous march for the opponent's 3rd down.
void darkSide(TFT_eSPI& tft, const LiveTeam& opponent);
// Four fingers up for the start of the 4th quarter. lines: "A|B|C".
void fourthQuarter(TFT_eSPI& tft, const LiveTeam& t, const char* lines);
// ---- before kickoff, in this order (see kickoff.h) ----
// A map of the US: a pin for each team's home, the flight to the game, then in
// close on its city. About 10 s. Shows nothing if there's no memory for it.
void roadTrip(TFT_eSPI& tft, const LiveData& d);
// "WELCOME TO <STADIUM>", then the teams fly in. About 10 s.
void arrive(TFT_eSPI& tft, const LiveData& d);
// The flag waving, with the words of the national anthem. About a minute.
void anthem(TFT_eSPI& tft);
// The ball has been kicked: "KICKOFF!".
// homeLore: the home team's lore (if a favourite), for its kickoff line.
void kickoff(TFT_eSPI& tft, const LiveData& d, const teams::Lore* homeLore = nullptr);

// arrive() and kickoff() in one, quicker: for a game we join just after it
// has started.
void welcome(TFT_eSPI& tft, const LiveData& d, const teams::Lore* homeLore = nullptr);
// A favourite's defensive stop with lore: the Cougar paw ("PAWS UP!") or the
// Texans' bulls on parade. Does nothing for teams without either.
void defensiveStop(TFT_eSPI& tft, const LiveTeam& t, const teams::Lore* lore, bool sack = false);
// Curtains in both teams' colours + "HALFTIME".
void halftimeIntro(TFT_eSPI& tft, const LiveData& d);
// Full-time celebration for the winning team.
void victory(TFT_eSPI& tft, const LiveData& d, bool homeWon,
             const teams::Lore* lore = nullptr);

// Chasing marquee bulbs around the edge of the screen (8 px in from each
// edge, radius 4). Call with an increasing phase to make them run.
void marquee(TFT_eSPI& tft, int phase, uint16_t bg);
constexpr int MARQUEE_INSET = 16;  // keep content inside this margin

// A team colour that stands out on the dark background (falls back to the
// alternate colour for very dark primaries, e.g. black or navy).
uint16_t vivid(const LiveTeam& t);
uint16_t vivid(uint16_t primary, uint16_t alt);
// A very dark team colour (Baylor's green), brightened to show up on screen.
uint16_t brighten(uint16_t c);
// Colour similarity, roughly as the eye sees it ("redmean" weighted RGB):
// 0 = identical, about 765 = black vs white.
int colorDist(uint16_t a, uint16_t b);
// True if `a` won't stand out on `b`: too similar a colour, or too close in
// brightness (e.g. yellow goalposts on Iowa gold, a brown ball on dark red).
bool clashes(uint16_t a, uint16_t b);
// `want` if it stands out on bg, else the first of `alts` that does, else
// whichever of the alts (or black/white) is most different in brightness.
uint16_t standOut(uint16_t want, uint16_t bg, std::initializer_list<uint16_t> alts = {});
// The two teams' colours for side-by-side use (win probability, stat bars,
// halftime curtains), changed so they don't look alike (e.g. two red teams).
void teamPair(const LiveData& d, uint16_t& away, uint16_t& home);
// Black or white, whichever reads better on bg.
uint16_t textOn(uint16_t bg);
// Big condensed "stadium" text (Anton font), centred at (x, y). Picks the
// largest size (72/40/28 px) that fits maxW. Transparent background.
// If it doesn't fit even at 28 px, it's cut short with "..".
void bigText(TFT_eSPI& tft, const String& s, int x, int y, int maxW, uint16_t fg,
             int shadow = 0, uint16_t shadowColor = TFT_BLACK, int largest = 0);
// The first `chars` letters of `s`, each where it'll be once they're all there.
void bigTyped(TFT_eSPI& tft, const String& s, int chars, int x, int y, int maxW, uint16_t fg,
              int shadow = 0, uint16_t shadowColor = TFT_BLACK, int largest = 0);
// True if bigText would fit `s` in maxW without cutting it short.
bool bigTextFits(TFT_eSPI& tft, const String& s, int maxW);

}  // namespace fx
