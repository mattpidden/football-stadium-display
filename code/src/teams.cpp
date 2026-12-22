#include "teams.h"

namespace teams {
namespace {

// ---- Miami Hurricanes (college, 2390) ----
const char* const MIAMI_FACTS[] = {
    "It's great to be a Miami Hurricane!",
    "Through the smoke: the Canes have run out of a smoke-filled tunnel since the 1950s",
    "Five national titles: 1983, 1987, 1989, 1991 and 2001",
    "Michael Irvin, Ray Lewis, Ed Reed, Sean Taylor, Warren Sapp. It's all about The U",
    "Before Hollywood, The Rock was a Canes defensive lineman on the 1991 title team",
    "Four fingers up when the 4th quarter starts. This is OUR 4th quarter",
    "Heisman winners: Vinny Testaverde (1986) and Gino Torretta (1992)",
    "C-A-N-E-S! Sebastian the Ibis spells it out after every touchdown",
};

// ---- Houston Cougars (college, 248) ----
const char* const COOGS_FACTS[] = {
    "Whose House? COOGS' HOUSE!",
    "The chant goes back to 1988, started by UH cheerleader Paul Pettit",
    "Paws up! The Cougar hand sign took hold after the 1976 win over Texas",
    "Andre Ware won the 1989 Heisman Trophy",
    "Cougar receiver Elmo Wright is credited with the first end zone dance",
    "Shasta does push-ups for every Cougar point",
    "Go Coogs!",
};

// ---- Houston Texans (NFL, 34) ----
const char* const TEXANS_FACTS[] = {
    "BATTLE RED!",
    "Battle Red Day: red jerseys and a sea of red in the stands since 2003",
    "Game one, 2002: the brand-new Texans beat Dallas 19-10",
    "J.J. Watt: three-time NFL Defensive Player of the Year",
    "Andre Johnson: the first Texan in the Hall of Fame (2024)",
    "C.J. Stroud: 2023 Offensive Rookie of the Year",
    "Toro, the Bull Pen Pep Band and the Texans Mariachi are fired up",
};

#define N(a) (int)(sizeof(a) / sizeof(a[0]))

const Lore LORE[] = {
    {"college-football", "2390", "MIAMI", MIAMI_FACTS, N(MIAMI_FACTS),
     TdChant::SpellOut, "CANES", "CANES!",
     /*firstDownCall*/ true, /*darkSideThirdDown*/ true,
     "THIS IS OUR|4TH|QUARTER", /*turnoverChain*/ true, /*pushUps*/ false, nullptr,
     "It's great to be a Miami Hurricane!"},
    {"college-football", "248", "HOUSTON", COOGS_FACTS, N(COOGS_FACTS),
     TdChant::CallResponse, "WHOSE HOUSE?", "COOGS' HOUSE!",
     false, false, nullptr, false, /*pushUps*/ true, "Shasta",
     "Whose House? COOGS' HOUSE!"},
    {"nfl", "34", "TEXANS", TEXANS_FACTS, N(TEXANS_FACTS),
     TdChant::None, nullptr, nullptr,
     false, false, nullptr, false, false, nullptr,
     "Battle Red! Texans win!"},
};

}  // namespace

const Lore* find(const String& league, const String& id) {
  for (const Lore& l : LORE) {
    if (league == l.league && id == l.id) return &l;
  }
  return nullptr;
}

}  // namespace teams
