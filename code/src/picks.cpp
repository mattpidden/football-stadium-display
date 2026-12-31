#include "picks.h"

#include <Preferences.h>

#include "cloud.h"

#include <cstddef>

namespace picks {
namespace {

constexpr uint8_t VERSION = 1;  // bump if Stored changes

struct StoredPick {
  char league;  // 'n' = NFL, 'c' = college
  char eventId[16];
  char away[8], home[8];
  int64_t start;
  uint8_t aboveFavs;
};
struct Stored {
  uint8_t version;
  uint8_t count;
  StoredPick items[MAX_PICKS];
};

std::vector<Entry> gList;
std::vector<String> gRemoved;

}  // namespace

Game Entry::view() const {
  if (loaded) return game;
  Game g;
  g.valid = true;
  g.eventId = eventId;
  g.league = league;
  g.start = start;
  g.state = "pre";
  g.away.abbr = g.away.name = away;
  g.home.abbr = g.home.name = home;
  return g;
}

std::vector<Entry>& all() { return gList; }

void load() {
  gList.clear();
  Preferences p;
  if (!p.begin("picks", true)) return;
  Stored s;
  memset(&s, 0, sizeof s);
  // Up to version 7 the list had room for 6 games, so a shorter one is fine
  // as long as every game it counts is there.
  size_t len = p.getBytesLength("list");
  bool ok = len >= offsetof(Stored, items) && len <= sizeof s && p.getBytes("list", &s, len) == len &&
            s.version == VERSION && s.count <= MAX_PICKS &&
            offsetof(Stored, items) + s.count * sizeof(StoredPick) <= len;
  p.end();
  if (!ok) return;
  for (int i = 0; i < s.count; i++) {
    const StoredPick& sp = s.items[i];
    Entry e;
    e.league = sp.league == 'n' ? "nfl" : "college-football";
    e.eventId = sp.eventId;
    e.away = sp.away;
    e.home = sp.home;
    e.start = (time_t)sp.start;
    e.aboveFavs = sp.aboveFavs;
    gList.push_back(e);
  }
}

void save() {
  Stored s;
  memset(&s, 0, sizeof s);
  s.version = VERSION;
  s.count = min<int>(gList.size(), MAX_PICKS);
  for (int i = 0; i < s.count; i++) {
    const Entry& e = gList[i];
    StoredPick& sp = s.items[i];
    sp.league = e.league == "nfl" ? 'n' : 'c';
    strlcpy(sp.eventId, e.eventId.c_str(), sizeof sp.eventId);
    strlcpy(sp.away, e.away.c_str(), sizeof sp.away);
    strlcpy(sp.home, e.home.c_str(), sizeof sp.home);
    sp.start = e.start;
    sp.aboveFavs = e.aboveFavs;
  }
  Preferences p;
  p.begin("picks", false);
  p.putBytes("list", &s, sizeof s);
  p.end();
}

int indexOf(const String& eventId) {
  for (size_t i = 0; i < gList.size(); i++) {
    if (gList[i].eventId == eventId) return i;
  }
  return -1;
}

bool contains(const String& eventId) { return indexOf(eventId) >= 0; }

bool add(const Game& g, bool aboveFavs, int at) {
  if ((int)gList.size() >= MAX_PICKS || contains(g.eventId)) return false;
  Entry e;
  e.league = g.league;
  e.eventId = g.eventId;
  e.away = g.away.abbr;
  e.home = g.home.abbr;
  e.start = g.start;
  e.aboveFavs = aboveFavs;
  e.game = g;
  e.loaded = true;
  e.nextFetchMs = millis();
  at = constrain(at, 0, (int)gList.size());
  gList.insert(gList.begin() + at, e);
  save();
  cloud::gamesChanged();
  return true;
}

void remove(int i, bool byUser) {
  if (i < 0 || i >= (int)gList.size()) return;
  if (byUser) gRemoved.push_back(gList[i].eventId);
  gList.erase(gList.begin() + i);
  save();
  if (byUser) cloud::gamesChanged();
}

void replace(const std::vector<Entry>& list) {
  std::vector<Entry> old;
  old.swap(gList);
  gList = list;
  for (const Entry& e : old)
    if (!contains(e.eventId)) gRemoved.push_back(e.eventId);
  save();
}

std::vector<String> takeRemoved() {
  std::vector<String> r;
  r.swap(gRemoved);
  return r;
}

}  // namespace picks
