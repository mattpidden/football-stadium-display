#pragma once
#include <Arduino.h>

// The stadium model's LED strips, run by a background task (~60 fps) so the
// screen animations don't have to drive them frame by frame.
//   Field strip (GPIO32): plain white for now.
//   Stand strip (GPIO25): a resting "base" look for the current screen (off
//   with no game, team colours during a game), and short effects that the
//   screen animations start in step with what they draw.
// Colours are the screen's RGB565 values.
namespace leds {

enum class Fx : uint8_t {
  Off,
  Solid,     // a
  Split,     // first half a, second half b (away / home)
  Strobe,    // a, b, white flashing (like the screen strobe)
  Stripes,   // bands of a and b sliding along (rev: the other way)
  Marquee,   // every 3rd LED lit in a, chasing; period = ms per step
  Wipe,      // a fills in from one end over `period` ms, over b
  Curtains,  // a from the start and b from the end meet in the middle
  Impact,    // white hit, then a shuddering and settling
  Blink,     // a / b alternating every `period` ms
  Chase,     // bright b band running along dim a, every `period` ms (rev: other way)
  Comet,     // a white ball with a tail runs the length over `period` ms, over b
  Sparkle,   // confetti: random twinkles of a, b and white over dim a
  Pulse,     // flash of a fading to b over `period` ms
  Towers,    // floodlights: 12 banks of a switch on, one every `period` ms
  Fingers,   // four blocks of a light one at a time (every `period` ms), over dim b
  Anthem,    // broad red, white and blue bands drifting slowly round
  Calendar,  // off-season: one LED per day to go (period = days), today's pulsing
};

void begin();
// What shows when no effect is running. Setting the same base again doesn't
// restart it (so a marquee keeps chasing smoothly across redraws).
void base(Fx fx, uint16_t a = 0, uint16_t b = 0, uint16_t period = 0, bool rev = false);
// No game on: stand and field sidelines both a faint white (10/255).
void off();
// Night mode: the no-game glow at this level instead (0 = off), or -1 for
// the normal faint glow. Games and effects aren't affected.
void setNight(int level);
// Starts an effect now (replacing any running one). It runs until done().
void play(Fx fx, uint16_t a = 0, uint16_t b = 0, uint16_t period = 0, bool rev = false);
// Back to the base look (stand and field).
void done();

// ---- field strip ----
// The field strip starts at the top-right corner and runs clockwise, so its
// four sides come in this order. A corner LED can belong to two sides.
enum Side : uint8_t { RIGHT, BOTTOM, LEFT, TOP, SIDES };
constexpr int FIELD_MAX = 216;  // the light board; a shorter strip works too
struct FieldMap {
  int16_t first[SIDES], last[SIDES];  // LED numbers, inclusive
};
// The saved map (or a guess for a ~140 LED strip if it was never calibrated).
FieldMap fieldMap();
bool fieldCalibrated();
void saveFieldMap(const FieldMap& m);
// Yard lines painted on the field, per sideline: the LED at each goal line
// and 10-yard line (11 lines, left goal line first, "left" being the yard-0
// end). Sideline 0 runs with the yards in strip order, sideline 1 against.
constexpr int YARD_LINES = 11;
struct YardMap {
  int16_t led[2][YARD_LINES];
};
// The saved map, or one worked out from the side calibration.
YardMap yardMap();
bool yardsCalibrated();
void saveYardMap(const YardMap& m);
// Which side of the field (TOP, BOTTOM...) sideline 0 / 1 is.
Side sidelineSide(int sideline);

// Calibration: show exactly these colours (0xRRGGBB, FIELD_MAX of them) on the
// field strip instead of the normal white. fieldPreviewEnd() goes back.
void fieldPreview(const uint32_t* px);
void fieldPreviewEnd();

// Field during a game. Positions are in yards along the field: 0 and 120 are
// the end lines, 10 and 110 the goal lines. The away team attacks toward 120.
struct FieldSit {
  bool markers = false;   // false: no line of scrimmage now (kickoff, breaks)
  float scrimmage = 60;   // blue LED
  float firstDown = -1;   // yellow LED (-1: none)
  int8_t ballDir = 0;     // +1 offence heading toward 120, -1 toward 0
};
// Sidelines white with the markers; markers slide to new spots.
void fieldGame(const FieldSit& s);

enum class FieldFx : uint8_t {
  Touchdown,  // the drive replayed to the end zone (dir: +1 toward 120), then a party
  Party,      // team colours racing round the field with sparkles
  Banks,      // floodlights: the field lights up in 12 banks, one every `period` ms
  Flood,      // bright white, settling to game brightness over `period` ms
  RunOut,     // away colour from the 0 end, home from the 120 end, meeting at midfield
  Blink,      // a / b every `period` ms
  Anthem,     // red, white and blue bands drifting slowly round the field
  // The other team scored: noticed, not celebrated. With period = 1, its drive
  // is replayed in colour a toward the end zone (dir); then that end zone
  // pulses gently a few times. Ends by itself after about 4 s.
  Notice,
};
// A field effect, until done(). It doesn't stop a stand effect, or the reverse.
void fieldPlay(FieldFx fx, uint16_t a = 0, uint16_t b = 0, uint16_t period = 0, int8_t dir = 0);

// Ends the running effect when it goes out of scope.
struct Scope {
  ~Scope() { done(); }
};

}  // namespace leds
