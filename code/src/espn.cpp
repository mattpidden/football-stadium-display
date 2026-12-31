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
  ev["id"] = true;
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
  t["color"] = true;              // /scoreboard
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
  g.eventId = ev["id"] | "";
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
    s.color = hex565(t["color"] | "", 0);
    int rank = cp["curatedRank"]["current"] | 0;
    s.rank = (rank >= 1 && rank <= 25) ? rank : 0;  // ESPN uses 99 for unranked
  }
}

// From a team's schedule (this season part, ~45 KB, filtered): the game being
// played, else the next one, else the most recent result. False if none;
// `reached` says whether ESPN answered at all.
bool fetchSchedule(const char* league, const String& teamId, Game& out, bool& reached) {
  reached = false;
  JsonDocument filter;
  eventFilter(filter["events"][0].to<JsonObject>());
  JsonDocument doc;
  if (!fetchJson(String(SITE) + league + "/teams/" + teamId + "/schedule", doc, filter)) return false;
  reached = true;
  JsonArrayConst evs = doc["events"];
  int live = -1, next = -1, last = -1;
  for (size_t i = 0; i < evs.size(); i++) {
    const char* st = evs[i]["competitions"][0]["status"]["type"]["state"] | "pre";
    if (!strcmp(st, "in") && live < 0) live = i;
    if (!strcmp(st, "pre") && next < 0) next = i;
    if (!strcmp(st, "post")) last = i;
  }
  int pick = live >= 0 ? live : next >= 0 ? next : last;
  if (pick < 0) return false;
  parseEvent(evs[pick], out);
  return true;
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
    // ESPN leaves nextEvent empty while the team's game is being played (and
    // sometimes otherwise), so look in the team's schedule instead.
    bool reached;
    if (!fetchSchedule(league, fav.id, out.game, reached)) {
      if (!reached) return false;  // couldn't ask: keep what we had, retry soon
      out.game = Game();
      out.message = "No upcoming games";
    }
  } else {
    parseEvent(ev, out.game);
  }
  out.game.league = league;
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
    out.game.league = cfp ? "college-football" : "nfl";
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

// ------------------------------------------------------ game-day reading --
namespace {

String lowerStatus(String s) {
  s.toLowerCase();
  return s;
}

// Recent headlines about one team, from its news feed. The feed mixes in
// league-wide pieces that tag dozens of teams, so keep only stories tagged
// with a few teams including this one, or that name it in the headline.
bool teamNews(const String& league, const Side& side, std::vector<NewsItem>& out, int maxKeep = 3,
              int maxDays = 7) {
  JsonDocument filter;
  JsonObject a = filter["articles"][0].to<JsonObject>();
  a["headline"] = true;
  a["published"] = true;
  a["type"] = true;
  a["categories"][0]["type"] = true;
  a["categories"][0]["teamId"] = true;
  JsonDocument doc;
  if (!fetchJson(String(SITE) + league + "/news?team=" + side.id + "&limit=15", doc, filter))
    return false;
  int kept = 0;
  time_t now = time(nullptr);
  for (JsonVariantConst art : doc["articles"].as<JsonArrayConst>()) {
    if (kept >= maxKeep) break;
    String type = art["type"] | "";
    if (type == "Media" || type == "Video") continue;
    String head = art["headline"] | "";
    if (head.isEmpty()) continue;
    time_t pub = parseIsoUtc(art["published"] | "");
    if (timeIsSet() && pub && now - pub > maxDays * 86400L) continue;  // recent only
    int teams = 0;
    bool tagged = false;
    for (JsonVariantConst c : art["categories"].as<JsonArrayConst>()) {
      if (strcmp(c["type"] | "", "team") != 0) continue;
      teams++;
      if (String((long)(c["teamId"] | 0)) == side.id) tagged = true;
    }
    bool named = side.name.length() && head.indexOf(side.name) >= 0;
    if (!named && !(tagged && teams <= 3)) continue;
    bool dup = false;
    for (auto& n : out) dup |= n.text == head;
    if (dup) continue;
    out.push_back({side.abbr + " NEWS", head});
    kept++;
  }
  return true;
}

}  // namespace

bool fetchTeamNews(const String& league, const Side& team, std::vector<NewsItem>& out) {
  return teamNews(league, team, out, 4, 21);  // the off-season is slow: 3 weeks back
}

bool fetchGameNews(const Game& g, std::vector<NewsItem>& out) {
  out.clear();
  JsonDocument filter;
  filter["article"]["headline"] = true;
  filter["pickcenter"][0]["details"] = true;
  filter["pickcenter"][0]["overUnder"] = true;
  filter["predictor"]["homeTeam"]["gameProjection"] = true;
  filter["predictor"]["awayTeam"]["gameProjection"] = true;
  JsonObject inj = filter["injuries"][0].to<JsonObject>();
  inj["team"]["abbreviation"] = true;
  JsonObject ip = inj["injuries"][0].to<JsonObject>();
  ip["status"] = true;
  ip["athlete"]["shortName"] = true;
  ip["details"]["type"] = true;
  JsonObject l5 = filter["lastFiveGames"][0].to<JsonObject>();
  l5["team"]["abbreviation"] = true;
  l5["events"][0]["gameResult"] = true;

  JsonDocument doc;
  bool ok = fetchJson(String(SITE) + g.league + "/summary?event=" + g.eventId, doc, filter);
  if (ok) {
    String preview = doc["article"]["headline"] | "";
    if (preview.length()) out.push_back({"GAME PREVIEW", preview});

    JsonVariantConst pc = doc["pickcenter"][0];
    String line = pc["details"] | "";
    float ou = pc["overUnder"] | 0.0f;
    if (line.length() || ou > 0) {
      String t = line;
      if (ou > 0) t += (t.length() ? ", over/under " : "Over/under ") + String(ou, ou == (int)ou ? 0 : 1);
      out.push_back({"THE LINE", t});
    }

    float hp = atof(doc["predictor"]["homeTeam"]["gameProjection"] | "0");
    float ap = atof(doc["predictor"]["awayTeam"]["gameProjection"] | "0");
    if (hp > 0 || ap > 0) {
      bool home = hp >= ap;
      out.push_back({"ESPN PREDICTOR", "ESPN's predictor gives " + (home ? g.home.name : g.away.name) +
                                           " a " + String((int)round(home ? hp : ap)) + "% chance to win"});
    }

    String form;
    for (JsonVariantConst t : doc["lastFiveGames"].as<JsonArrayConst>()) {
      int w = 0, l = 0, ties = 0;
      for (JsonVariantConst e : t["events"].as<JsonArrayConst>()) {
        const char* r = e["gameResult"] | "";
        if (*r == 'W') w++;
        else if (*r == 'L') l++;
        else if (*r == 'T') ties++;
      }
      if (w + l + ties == 0) continue;
      if (form.length()) form += "     ";
      form += String(t["team"]["abbreviation"] | "") + " " + w + "-" + l + (ties ? "-" + String(ties) : "");
    }
    if (form.length()) out.push_back({"LAST 5 GAMES", form});

    for (JsonVariantConst t : doc["injuries"].as<JsonArrayConst>()) {
      String list;
      int n = 0;
      for (JsonVariantConst i : t["injuries"].as<JsonArrayConst>()) {
        String st = i["status"] | "";
        if (st != "Out" && st != "Doubtful" && st != "Questionable") continue;
        if (n++ >= 3) break;
        if (list.length()) list += ", ";
        list += String(i["athlete"]["shortName"] | "");
        String why = i["details"]["type"] | "";
        list += (why.length() ? " (" + why + ") " : String(" ")) + lowerStatus(st);
      }
      if (list.length()) out.push_back({"INJURY REPORT - " + String(t["team"]["abbreviation"] | ""), list});
    }
  }
  teamNews(g.league, g.away, out);
  teamNews(g.league, g.home, out);
  Serial.printf("[news] %s: %d items\n", g.eventId.c_str(), (int)out.size());
  return ok || !out.empty();
}

// ---------------------------------------------------------- picked games --

bool fetchEvent(const String& league, const String& eventId, Game& out) {
  JsonDocument filter;
  eventFilter(filter.to<JsonObject>());
  JsonDocument doc;
  if (!fetchJson(String(SITE) + league + "/scoreboard/" + eventId, doc, filter)) return false;
  if ((doc["id"] | "")[0] == 0) return false;
  parseEvent(doc.as<JsonVariantConst>(), out);
  out.league = league;
  return true;
}

bool fetchDayGames(const String& league, const String& yyyymmdd, std::vector<Game>& out) {
  out.clear();
  String url = String(SITE) + league + "/scoreboard?dates=" + yyyymmdd +
               (league == "nfl" ? "&limit=50" : "&groups=80&limit=200");
  JsonDocument filter;
  JsonObject ev = filter["events"][0].to<JsonObject>();
  ev["id"] = true;
  ev["date"] = true;
  ev["timeValid"] = true;
  ev["week"]["text"] = true;
  JsonObject c = ev["competitions"][0].to<JsonObject>();
  c["neutralSite"] = true;
  c["broadcasts"][0]["names"] = true;
  c["status"]["type"]["state"] = true;
  c["status"]["type"]["shortDetail"] = true;
  c["notes"][0]["headline"] = true;
  JsonObject cp = c["competitors"][0].to<JsonObject>();
  cp["homeAway"] = true;
  cp["score"] = true;
  cp["curatedRank"]["current"] = true;
  teamFieldsFilter(cp["team"].to<JsonObject>());  // no logos or venue: a Saturday has ~60 games

  JsonDocument doc;
  if (!fetchJson(url, doc, filter)) return false;
  for (JsonVariantConst e : doc["events"].as<JsonArrayConst>()) {
    Game g;
    parseEvent(e, g);
    if (g.state == "post" || g.eventId.isEmpty()) continue;
    g.league = league;
    out.push_back(g);
  }
  std::sort(out.begin(), out.end(), [](const Game& a, const Game& b) {
    if ((a.state == "in") != (b.state == "in")) return a.state == "in";  // live first
    return a.start < b.start;
  });
  return true;
}

// ------------------------------------------------------------------ live --

bool fetchLive(const String& league, const String& eventId, LiveData& d) {
  JsonDocument filter;
  filter["week"]["text"] = true;
  JsonObject c = filter["competitions"][0].to<JsonObject>();
  c["venue"]["fullName"] = true;
  c["venue"]["address"]["city"] = true;
  c["venue"]["address"]["state"] = true;
  c["broadcasts"][0]["names"] = true;
  c["notes"][0]["headline"] = true;
  JsonObject st = c["status"].to<JsonObject>();
  st["displayClock"] = true;
  st["period"] = true;
  st["type"]["name"] = true;
  st["type"]["state"] = true;
  st["type"]["shortDetail"] = true;
  JsonObject cp = c["competitors"][0].to<JsonObject>();
  cp["homeAway"] = true;
  cp["score"] = true;
  cp["records"][0]["summary"] = true;
  cp["linescores"][0]["value"] = true;
  cp["curatedRank"]["current"] = true;
  JsonObject t = cp["team"].to<JsonObject>();
  teamFieldsFilter(t);
  t["logo"] = true;
  t["color"] = true;
  t["alternateColor"] = true;
  JsonObject s = c["situation"].to<JsonObject>();
  for (const char* k : {"down", "distance", "yardLine", "possession", "downDistanceText",
                        "isRedZone", "homeTimeouts", "awayTimeouts"}) {
    s[k] = true;
  }
  JsonObject lp = s["lastPlay"].to<JsonObject>();
  lp["id"] = true;
  lp["type"]["text"] = true;
  lp["text"] = true;
  lp["team"]["id"] = true;
  lp["probability"]["homeWinPercentage"] = true;
  JsonObject ld = c["leaders"][0].to<JsonObject>();
  ld["name"] = true;
  ld["leaders"][0]["displayValue"] = true;
  ld["leaders"][0]["athlete"]["shortName"] = true;
  ld["leaders"][0]["team"]["id"] = true;

  JsonDocument doc;
  if (!fetchJson(String(SITE) + league + "/scoreboard/" + eventId, doc, filter)) return false;

  d = LiveData();
  d.ok = true;
  d.eventId = eventId;
  d.league = league;
  JsonVariantConst comp = doc["competitions"][0];
  JsonVariantConst status = comp["status"];
  d.state = status["type"]["state"] | "pre";
  d.statusName = status["type"]["name"] | "";
  d.detail = status["type"]["shortDetail"] | "";
  d.clock = status["displayClock"] | "";
  d.period = status["period"] | 0;
  const char* note = comp["notes"][0]["headline"] | "";
  d.label = *note ? shortenNote(note) : String(doc["week"]["text"] | "");
  d.tv = comp["broadcasts"][0]["names"][0] | "";
  d.venue = comp["venue"]["fullName"] | "";
  d.city = comp["venue"]["address"]["city"] | "";
  d.region = comp["venue"]["address"]["state"] | "";

  for (JsonVariantConst x : comp["competitors"].as<JsonArrayConst>()) {
    LiveTeam& lt = strcmp(x["homeAway"] | "", "home") == 0 ? d.home : d.away;
    JsonVariantConst tm = x["team"];
    lt.id = tm["id"] | "";
    lt.abbr = tm["abbreviation"] | "";
    lt.name = tm["shortDisplayName"] | "";
    lt.logo = tm["logo"] | "";
    lt.color = hex565(tm["color"] | "", col::panelHi);
    lt.alt = hex565(tm["alternateColor"] | "", col::text);
    lt.score = scoreText(x["score"]).toInt();
    lt.record = x["records"][0]["summary"] | "";
    int rank = x["curatedRank"]["current"] | 0;
    lt.rank = (rank >= 1 && rank <= 25) ? rank : 0;
    for (JsonVariantConst ls : x["linescores"].as<JsonArrayConst>()) {
      lt.lines.push_back((int)(ls["value"] | 0.0f));
    }
  }

  JsonVariantConst s2 = comp["situation"];
  if (!s2.isNull()) {
    d.hasSit = true;
    d.down = s2["down"] | 0;
    d.distance = s2["distance"] | 0;
    d.yardLine = s2["yardLine"] | -1;
    d.possession = s2["possession"] | "";
    d.downDist = s2["downDistanceText"] | "";
    d.redZone = s2["isRedZone"] | false;
    d.home.timeouts = s2["homeTimeouts"] | -1;
    d.away.timeouts = s2["awayTimeouts"] | -1;
    JsonVariantConst p = s2["lastPlay"];
    d.lastPlayId = p["id"] | "";
    d.lastPlayType = p["type"]["text"] | "";
    d.lastPlayText = p["text"] | "";
    d.lastPlayText.trim();
    d.lastPlayTeam = p["team"]["id"] | "";
    JsonVariantConst wp = p["probability"]["homeWinPercentage"];
    if (wp.is<float>()) d.homeWinPct = wp.as<float>();
  }

  for (JsonVariantConst L : comp["leaders"].as<JsonArrayConst>()) {
    if (d.leaderCount >= 3) break;
    String name = L["name"] | "";
    const char* label = name == "passingYards"   ? "PASSING"
                        : name == "rushingYards"   ? "RUSHING"
                        : name == "receivingYards" ? "RECEIVING"
                                                   : nullptr;
    JsonVariantConst top = L["leaders"][0];
    if (!label || top.isNull()) continue;
    Leader& ld2 = d.leaders[d.leaderCount++];
    ld2.stat = label;
    ld2.athlete = top["athlete"]["shortName"] | "";
    ld2.value = top["displayValue"] | "";
    ld2.teamId = top["team"]["id"] | "";
  }
  return true;
}

bool fetchTeamStats(const LiveData& d, std::vector<StatLine>& out) {
  static const struct {
    const char* key;
    const char* label;
  } WANT[] = {
      {"totalYards", "Total yards"}, {"netPassingYards", "Passing"},
      {"rushingYards", "Rushing"},   {"firstDowns", "1st downs"},
      {"thirdDownEff", "3rd downs"}, {"turnovers", "Turnovers"},
      {"possessionTime", "Possession"},
  };
  JsonDocument filter;
  JsonObject t = filter["boxscore"]["teams"][0].to<JsonObject>();
  t["team"]["id"] = true;
  t["statistics"][0]["name"] = true;
  t["statistics"][0]["displayValue"] = true;

  JsonDocument doc;
  if (!fetchJson(String(SITE) + d.league + "/summary?event=" + d.eventId, doc, filter)) return false;

  out.clear();
  for (auto& w : WANT) out.push_back({w.label, "", ""});
  for (JsonVariantConst team : doc["boxscore"]["teams"].as<JsonArrayConst>()) {
    bool home = d.home.id == (team["team"]["id"] | "");
    for (JsonVariantConst st : team["statistics"].as<JsonArrayConst>()) {
      const char* name = st["name"] | "";
      for (size_t i = 0; i < sizeof(WANT) / sizeof(WANT[0]); i++) {
        if (strcmp(name, WANT[i].key) != 0) continue;
        String v = st["displayValue"] | "";
        v.trim();
        (home ? out[i].home : out[i].away) = v;
      }
    }
  }
  out.erase(std::remove_if(out.begin(), out.end(),
                           [](const StatLine& l) { return l.away.isEmpty() && l.home.isEmpty(); }),
            out.end());
  return !out.empty();
}

bool fetchPlayTiming(const String& league, const String& eventId, const String& playId,
                     PlayTiming& out) {
  JsonDocument filter;
  filter["wallclock"] = true;
  filter["clock"]["value"] = true;
  filter["period"]["number"] = true;
  JsonDocument doc;
  String url = "https://sports.core.api.espn.com/v2/sports/football/leagues/" + league +
               "/events/" + eventId + "/competitions/" + eventId + "/plays/" + playId;
  if (!fetchJson(url, doc, filter)) return false;
  out.wallclock = parseIsoUtc(doc["wallclock"] | "");
  out.clockSecs = (int)(doc["clock"]["value"] | -1.0f);
  out.period = doc["period"]["number"] | 0;
  return out.wallclock > 0 && out.clockSecs >= 0;
}

bool fetchTimeoutPlays(const String& league, const String& eventId, std::vector<TimeoutPlay>& out) {
  JsonDocument filter;
  JsonObject it = filter["items"][0].to<JsonObject>();
  it["id"] = true;
  it["type"]["text"] = true;
  it["team"]["$ref"] = true;
  it["period"]["number"] = true;
  it["text"] = true;
  JsonDocument doc;
  String url = "https://sports.core.api.espn.com/v2/sports/football/leagues/" + league +
               "/events/" + eventId + "/competitions/" + eventId + "/plays?limit=400";
  if (!fetchJson(url, doc, filter)) return false;
  out.clear();
  for (JsonVariantConst p : doc["items"].as<JsonArrayConst>()) {
    if (strcmp(p["type"]["text"] | "", "Timeout") != 0) continue;  // not "Official Timeout"
    // ".../teams/2633?lang=en" -> "2633"
    String ref = p["team"]["$ref"] | "";
    int a = ref.indexOf("/teams/");
    if (a < 0) continue;
    int b = ref.indexOf('?', a);
    TimeoutPlay t;
    t.id = p["id"] | "";
    t.teamId = ref.substring(a + 7, b < 0 ? ref.length() : b);
    t.period = p["period"]["number"] | 0;
    t.text = p["text"] | "";
    out.push_back(t);
  }
  return true;
}
