#pragma once
#include <Arduino.h>

// What a favourite follows: one team, or a whole playoff bracket.
enum class FavKind : uint8_t { NflTeam = 0, CfbTeam = 1, Cfp = 2, NflPlayoffs = 3 };

struct Fav {
  FavKind kind;
  char id[8];     // ESPN team id ("cfp" / "nflpo" for the playoff feeds)
  char abbr[8];   // e.g. "KC"
  char name[24];  // e.g. "Chiefs"
};

constexpr int MAX_FAVS = 4;  // the 4th small card is for picked games

// Ordered: items[0] is the favourite and gets the big card.
struct Favs {
  uint8_t count = 0;
  Fav items[MAX_FAVS];

  bool contains(FavKind k, const char* id) const;
  bool add(FavKind k, const char* id, const char* abbr, const char* name);
};

// Saved in NVS flash next to the Wi-Fi credentials.
bool loadFavs(Favs& f);  // false if none saved yet
void saveFavs(const Favs& f);

struct TzOption {
  const char* label;
  const char* posix;  // POSIX TZ string incl. daylight-saving rules
};
extern const TzOption TIMEZONES[];
extern const int TIMEZONE_COUNT;
// Screen rotation: 3 (default) or 1, i.e. landscape either way up.
int loadRotation();
void saveRotation(int r);
int loadTzIndex();  // -1 if never chosen
void saveTzIndex(int i);
// TV delay: live updates are held back this many seconds so the display
// doesn't spoil what's about to happen on a TV or stream that's behind.
extern const int TV_DELAYS[];  // the choices offered in Settings, in seconds
extern const int TV_DELAY_COUNT;
int loadTvDelay();  // 0 = off
void saveTvDelay(int secs);
