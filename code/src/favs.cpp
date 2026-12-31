#include "favs.h"

#include <Preferences.h>

namespace {
constexpr uint8_t FAVS_VERSION = 1;  // bump if the Fav layout changes
// Room in the saved list. Every version so far has saved 5 slots: changing this
// would lose the favourites people already have.
constexpr int STORED_SLOTS = 5;
static_assert(MAX_FAVS <= STORED_SLOTS, "favourites wouldn't fit in the saved list");
struct Stored {
  uint8_t version;
  uint8_t count;
  Fav items[STORED_SLOTS];
};
}  // namespace

const TzOption TIMEZONES[] = {
    {"US Eastern", "EST5EDT,M3.2.0,M11.1.0"},
    {"US Central", "CST6CDT,M3.2.0,M11.1.0"},
    {"US Mountain", "MST7MDT,M3.2.0,M11.1.0"},
    {"Arizona", "MST7"},
    {"US Pacific", "PST8PDT,M3.2.0,M11.1.0"},
    {"Alaska", "AKST9AKDT,M3.2.0,M11.1.0"},
    {"Hawaii", "HST10"},
    {"UK & Ireland", "GMT0BST,M3.5.0/1,M10.5.0"},
    {"Central Europe", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"UTC", "UTC0"},
};
const int TIMEZONE_COUNT = sizeof(TIMEZONES) / sizeof(TIMEZONES[0]);

bool Favs::contains(FavKind k, const char* id) const {
  for (int i = 0; i < count; i++) {
    if (items[i].kind == k && strcmp(items[i].id, id) == 0) return true;
  }
  return false;
}

bool Favs::add(FavKind k, const char* id, const char* abbr, const char* name) {
  if (count >= MAX_FAVS || contains(k, id)) return false;
  Fav& f = items[count++];
  f.kind = k;
  strlcpy(f.id, id, sizeof(f.id));
  strlcpy(f.abbr, abbr, sizeof(f.abbr));
  strlcpy(f.name, name, sizeof(f.name));
  return true;
}

bool loadFavs(Favs& f) {
  Preferences prefs;
  if (!prefs.begin("app", true)) return false;
  Stored s;
  bool ok = prefs.getBytesLength("favs") == sizeof(s) &&
            prefs.getBytes("favs", &s, sizeof(s)) == sizeof(s) &&
            s.version == FAVS_VERSION && s.count > 0 && s.count <= STORED_SLOTS;
  prefs.end();
  if (!ok) return false;
  f = Favs();
  f.count = min<int>(s.count, MAX_FAVS);
  memcpy(f.items, s.items, f.count * sizeof(Fav));
  return true;
}

void saveFavs(const Favs& f) {
  Stored s;
  memset(&s, 0, sizeof s);
  s.version = FAVS_VERSION;
  s.count = f.count;
  memcpy(s.items, f.items, f.count * sizeof(Fav));
  Preferences prefs;
  prefs.begin("app", false);
  prefs.putBytes("favs", &s, sizeof(s));
  prefs.end();
}

int loadRotation() {
  Preferences prefs;
  if (!prefs.begin("app", true)) return 3;
  int r = prefs.getInt("rot", 3);
  prefs.end();
  return r == 1 ? 1 : 3;
}

void saveRotation(int r) {
  Preferences prefs;
  prefs.begin("app", false);
  prefs.putInt("rot", r);
  prefs.end();
}

int loadTzIndex() {
  Preferences prefs;
  if (!prefs.begin("app", true)) return -1;
  int i = prefs.getInt("tz", -1);
  prefs.end();
  return (i >= 0 && i < TIMEZONE_COUNT) ? i : -1;
}

void saveTzIndex(int i) {
  Preferences prefs;
  prefs.begin("app", false);
  prefs.putInt("tz", i);
  prefs.end();
}

const int TV_DELAYS[] = {0, 10, 20, 30, 45, 60, 90, 120};
const int TV_DELAY_COUNT = sizeof(TV_DELAYS) / sizeof(TV_DELAYS[0]);

int loadTvDelay() {
  Preferences prefs;
  if (!prefs.begin("app", true)) return 0;
  int s = prefs.getInt("delay", 0);
  prefs.end();
  return constrain(s, 0, 300);
}

void saveTvDelay(int secs) {
  Preferences prefs;
  prefs.begin("app", false);
  prefs.putInt("delay", secs);
  prefs.end();
}
