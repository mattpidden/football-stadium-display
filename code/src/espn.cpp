#include "espn.h"

#include <algorithm>

#include "net.h"
#include "time_util.h"
#include "ui.h"

// ESPN's free, unofficial "site" API. Responses are large and full of things
// we don't need (links, alt logos, stats), so every request uses an
// ArduinoJson filter: only the fields listed here are ever stored.

const Conference FBS_CONFERENCES[] = {
    {1, "ACC"},           {151, "American"}, {4, "Big 12"},
    {5, "Big Ten"},       {12, "Conference USA"}, {18, "Independents"},
    {15, "MAC"},          {17, "Mountain West"},  {9, "Pac-12"},
    {8, "SEC"},           {37, "Sun Belt"},
};
const int FBS_CONFERENCE_COUNT = sizeof(FBS_CONFERENCES) / sizeof(FBS_CONFERENCES[0]);

namespace {

const char* const SITE = "https://site.api.espn.com/apis/site/v2/sports/football/";
const char* const STANDINGS = "https://site.api.espn.com/apis/v2/sports/football/";

void addTeam(std::vector<TeamEntry>& v, JsonVariantConst t) {
  String id = t["id"] | "";
  if (id.isEmpty()) return;
  for (auto& e : v) if (e.id == id) return;  // de-dupe
  v.push_back({id, t["abbreviation"] | "", t["shortDisplayName"] | ""});
}

void sortByName(std::vector<TeamEntry>& v) {
  std::sort(v.begin(), v.end(),
            [](const TeamEntry& a, const TeamEntry& b) { return a.name < b.name; });
}

void teamFieldsFilter(JsonObject t) {
  t["id"] = true;
  t["abbreviation"] = true;
  t["shortDisplayName"] = true;
}

// Fields we keep from one event (same shape in /teams/{id} and /scoreboard).
void eventFilter(JsonObject ev) {
  ev["date"] = true;
  ev["timeValid"] = true;
  ev["week"]["text"] = true;
  JsonObject c = ev["competitions"][0].to<JsonObject>();
  c["neutralSite"] = true;
  c["venue"]["fullName"] = true;
  c["broadcasts"][0]["media"]["shortName"] = true;  // /teams format
  c["broadcasts"][0]["names"] = true;               // /scoreboard format
  c["status"]["type"]["state"] = true;
  c["status"]["type"]["shortDetail"] = true;
  c["notes"][0]["headline"] = true;
  JsonObject cp = c["competitors"][0].to<JsonObject>();
  cp["homeAway"] = true;
  cp["score"] = true;
  cp["curatedRank"]["current"] = true;
  JsonObject t = cp["team"].to<JsonObject>();
  teamFieldsFilter(t);
  t["logo"] = true;               // /scoreboard
  t["logos"][0]["href"] = true;   // /teams
}

// "College Football Playoff Quarterfinal at the Rose Bowl Presented by X"
//   -> "CFP Quarterfinal - Rose Bowl"
String shortenNote(String s) {
  int p = s.indexOf(" Presented by");
  if (p > 0) s = s.substring(0, p);
  s.replace("College Football Playoff", "CFP");
  s.replace(" Game", "");
  s.replace(" at the ", " - ");
  s.trim();
  return s;
}

String scoreText(JsonVariantConst sc) {
  if (sc.is<const char*>()) return sc.as<const char*>();
  if (sc["displayValue"].is<const char*>()) return sc["displayValue"].as<const char*>();
  if (sc.is<int>()) return String(sc.as<int>());
  if (sc["value"].is<float>()) return String((int)sc["value"].as<float>());
  return "";
}

void parseEvent(JsonVariantConst ev, Game& g) {
  g = Game();
  g.valid = true;
  g.start = parseIsoUtc(ev["date"] | "");
  g.timeValid = ev["timeValid"] | true;

  JsonVariantConst c = ev["competitions"][0];
  g.neutral = c["neutralSite"] | false;
  g.venue = c["venue"]["fullName"] | "";
  g.state = c["status"]["type"]["state"] | "pre";
  g.detail = c["status"]["type"]["shortDetail"] | "";

  JsonVariantConst b = c["broadcasts"][0];
  if (b["media"]["shortName"].is<const char*>()) g.tv = b["media"]["shortName"].as<const char*>();
  else if (b["names"][0].is<const char*>()) g.tv = b["names"][0].as<const char*>();

  const char* note = c["notes"][0]["headline"] | "";
  g.label = *note ? shortenNote(note) : String(ev["week"]["text"] | "");

  for (JsonVariantConst cp : c["competitors"].as<JsonArrayConst>()) {
    Side& s = strcmp(cp["homeAway"] | "", "home") == 0 ? g.home : g.away;
    JsonVariantConst t = cp["team"];
    s.id = t["id"] | "";
    s.abbr = t["abbreviation"] | "";
    s.name = t["shortDisplayName"] | "";
    const char* logo = t["logo"].as<const char*>();
    if (!logo) logo = t["logos"][0]["href"].as<const char*>();
    s.logo = logo ? logo : "";
    s.score = scoreText(cp["score"]);
    int rank = cp["curatedRank"]["current"] | 0;
    s.rank = (rank >= 1 && rank <= 25) ? rank : 0;  // ESPN uses 99 for unranked
  }
}

bool fetchTeam(const Fav& fav, FavData& out) {
  const char* league = fav.kind == FavKind::NflTeam ? "nfl" : "college-football";
  JsonDocument filter;
  filter["team"]["color"] = true;
  filter["team"]["logos"][0]["href"] = true;
  filter["team"]["record"]["items"][0]["summary"] = true;
  eventFilter(filter["team"]["nextEvent"][0].to<JsonObject>());

  JsonDocument doc;
  if (!fetchJson(String(SITE) + league + "/teams/" + fav.id, doc, filter)) return false;

  JsonVariantConst t = doc["team"];
  out.color = hex565(t["color"] | "", col::accent);
  out.teamLogo = t["logos"][0]["href"] | "";
  out.record = t["record"]["items"][0]["summary"] | "";
  JsonVariantConst ev = t["nextEvent"][0];
  if (ev.isNull()) {
    out.game = Game();
    out.message = "No upcoming games";
  } else {
    parseEvent(ev, out.game);
  }
  return true;
}

// Playoff "favourites" use the scoreboard: pick the live game, else the next
// scheduled one, else the most recent result.
bool fetchPlayoffs(const Fav& fav, FavData& out) {
  bool cfp = fav.kind == FavKind::Cfp;
  String url = String(SITE) + (cfp ? "college-football/scoreboard?seasontype=3&week=999&groups=80&limit=50"
                                   : "nfl/scoreboard?seasontype=3&limit=50");
  JsonDocument filter;
  JsonObject ev = filter["events"][0].to<JsonObject>();
  ev["season"]["type"] = true;
  eventFilter(ev);

  JsonDocument doc;
  if (!fetchJson(url, doc, filter)) return false;

  JsonArrayConst evs = doc["events"];
  int live = -1, next = -1, last = -1;
  for (size_t i = 0; i < evs.size(); i++) {
    // Before the playoffs start ESPN returns regular-season games; skip them.
    if ((evs[i]["season"]["type"] | 0) != 3) continue;
    const char* st = evs[i]["competitions"][0]["status"]["type"]["state"] | "pre";
    if (!strcmp(st, "in") && live < 0) live = i;
    if (!strcmp(st, "pre") && next < 0) next = i;
    if (!strcmp(st, "post")) last = i;
  }
  int pick = live >= 0 ? live : next >= 0 ? next : last;

  out.color = cfp ? col::gold : rgb(70, 120, 210);
  out.teamLogo = "";
  out.record = "";
  if (pick < 0) {
    out.game = Game();
    out.message = cfp ? "No playoff games scheduled" : "Playoffs not scheduled yet";
  } else {
    parseEvent(evs[pick], out.game);
  }
  return true;
}

}  // namespace

bool fetchNflDivisions(std::vector<TeamGroup>& out) {
  JsonDocument filter;
  JsonObject div = filter["children"][0]["children"][0].to<JsonObject>();
  div["name"] = true;
  teamFieldsFilter(div["standings"]["entries"][0]["team"].to<JsonObject>());

  JsonDocument doc;
  if (!fetchJson(String(STANDINGS) + "nfl/standings?level=3", doc, filter)) return false;

  out.clear();
  for (JsonVariantConst conf : doc["children"].as<JsonArrayConst>()) {
    for (JsonVariantConst d : conf["children"].as<JsonArrayConst>()) {
      TeamGroup g;
      g.name = d["name"] | "";
      for (JsonVariantConst e : d["standings"]["entries"].as<JsonArrayConst>()) {
        addTeam(g.teams, e["team"]);
      }
      sortByName(g.teams);
      out.push_back(g);
    }
  }
  return !out.empty();
}

bool fetchConferenceTeams(int confId, std::vector<TeamEntry>& out) {
  // Most conferences list teams at the top level; ones with divisions
  // (e.g. Sun Belt East/West) nest them under children.
  JsonDocument filter;
  teamFieldsFilter(filter["standings"]["entries"][0]["team"].to<JsonObject>());
  teamFieldsFilter(filter["children"][0]["standings"]["entries"][0]["team"].to<JsonObject>());

  JsonDocument doc;
  String url = String(STANDINGS) + "college-football/standings?group=" + confId;
  if (!fetchJson(url, doc, filter)) return false;

  out.clear();
  for (JsonVariantConst e : doc["standings"]["entries"].as<JsonArrayConst>()) {
    addTeam(out, e["team"]);
  }
  for (JsonVariantConst ch : doc["children"].as<JsonArrayConst>()) {
    for (JsonVariantConst e : ch["standings"]["entries"].as<JsonArrayConst>()) {
      addTeam(out, e["team"]);
    }
  }
  sortByName(out);
  return !out.empty();
}

bool fetchFavData(const Fav& fav, FavData& out) {
  bool ok = (fav.kind == FavKind::NflTeam || fav.kind == FavKind::CfbTeam)
                ? fetchTeam(fav, out)
                : fetchPlayoffs(fav, out);
  if (ok) out.loaded = true;
  return ok;
}
