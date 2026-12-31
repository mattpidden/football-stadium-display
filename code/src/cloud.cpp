#include "cloud.h"

#include <ArduinoJson.h>
#include <Preferences.h>
#include <WiFi.h>

#include <atomic>
#include <new>
#include <vector>

#include "cloud_config.h"
#include "dashboard.h"
#include "espn.h"
#include "logos.h"
#include "net.h"
#include "night.h"
#include "ota.h"
#include "picks.h"
#include "settings.h"
#include "time_util.h"

namespace cloud {
namespace {

constexpr uint32_t FIRST_MS = 15000;
constexpr long EVERY_SECS = 15 * 60;  // looks for edits at :00, :15, :30 and :45
constexpr uint32_t SOON_MS = 2000;
constexpr uint32_t WATCH_MS = 5000;  // notices changes made on the unit
constexpr uint32_t RETRY_MS[] = {60000, 2 * 60000, 5 * 60000, 15 * 60000};
// A check needs ~60 KB for a moment. It never takes the last of the memory.
constexpr uint32_t MIN_FREE = 110 * 1024, MIN_BLOCK = 45 * 1024;

const char* const DOCS =
    "https://firestore.googleapis.com/v1/projects/" CLOUD_PROJECT "/databases/(default)/documents/units/";

// ---- the four things that can be edited, as plain text ----
enum { NAME, TEAMS, GAMES, SETTINGS, PARTS };
const char* const PART_NAMES[PARTS] = {"name", "teams", "games", "settings"};

enum { TZ, DELAY, BRIGHT, NIGHT, FROM, TO, LIGHTS, SCREEN, KEYS };
const char* const KEY_NAMES[KEYS] = {"timeZone",   "tvDelay",  "brightness",  "nightMode",
                                     "nightStarts", "nightEnds", "nightLights", "nightScreen"};
const char* const SCREENS[4] = {"Day", "Dim", "Off", "Low"};  // in night::Screen's order
constexpr int BRIGHTNESS[night::DAY_LEVEL_COUNT] = {25, 50, 75, 100};

struct Values {  // what the parts hold
  String name;
  std::vector<String> teams, games;
  String settings[KEYS];

  // One text for a part, to compare and remember.
  String text(int part) const {
    String s;
    if (part == NAME) s = name;
    if (part == TEAMS) for (const String& t : teams) s += t + "\n";
    if (part == GAMES) for (const String& t : games) s += t + "\n";
    if (part == SETTINGS) for (const String& t : settings) s += t + "\n";
    return s;
  }
};

uint32_t hashOf(const String& s) {
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < s.length(); i++) h = (h ^ (uint8_t)s[i]) * 16777619u;
  return h;
}

String teamText(const Fav& f) {
  if (f.kind == FavKind::Cfp) return "CFP";
  if (f.kind == FavKind::NflPlayoffs) return "NFL Playoffs";
  return String(f.kind == FavKind::NflTeam ? "NFL: " : "College: ") + f.name;
}

String gameText(const picks::Entry& e) {  // "NFL: KC @ LAC, Sat Jan 2"
  struct tm k;
  localtime_r(&e.start, &k);
  char date[16];
  strftime(date, sizeof date, "%a %b ", &k);
  return String(e.league == "nfl" ? "NFL: " : "College: ") + e.away + " @ " + e.home + ", " + date + k.tm_mday +
         (e.aboveFavs ? ", show first" : "");
}

struct UnitSettings {
  int tz = 0, delay = 0;
  night::Settings night;
};

UnitSettings currentSettings() {
  UnitSettings s;
  s.tz = max(0, loadTzIndex());
  s.delay = loadTvDelay();
  s.night = night::load();
  return s;
}

void settingsText(const UnitSettings& s, String out[KEYS]) {
  out[TZ] = TIMEZONES[s.tz].label;
  out[DELAY] = String(s.delay);
  out[BRIGHT] = String(BRIGHTNESS[s.night.day]);
  out[NIGHT] = s.night.on ? "true" : "false";
  out[FROM] = night::hourLabel(s.night.from);
  out[TO] = night::hourLabel(s.night.to);
  out[LIGHTS] = s.night.faint ? "Faint" : "Off";
  out[SCREEN] = SCREENS[(int)s.night.screen];
}

Values valuesNow(const Favs& favs) {
  Values v;
  v.name = name();
  for (int i = 0; i < favs.count; i++) v.teams.push_back(teamText(favs.items[i]));
  for (const picks::Entry& e : picks::all()) v.games.push_back(gameText(e));
  settingsText(currentSettings(), v.settings);
  return v;
}

// ---- one check: made by the main loop, done by the task ----
struct NewGame {
  int existing = -1;  // one that's already picked (its place in the old list)
  picks::Entry entry;
  bool first = false;
};
// What each side held when they last agreed (hashes), to tell which has been
// edited since.
struct Synced {
  uint32_t here[PARTS], there[PARTS];
};
struct Job {
  // What the unit has
  Values here;
  Favs favs;
  UnitSettings settings;
  std::vector<FavGame> favGames;
  Synced synced;
  bool gamesEdited = false;  // by somebody at the unit, since the last check
  // How it went
  bool ok = false, again = false;
  bool changed[PARTS] = {};  // edited online: the main loop takes these over
  uint32_t taken[PARTS];
  String newName;
  Favs newFavs;
  std::vector<NewGame> newGames;
  UnitSettings newSettings;
};
Job* job = nullptr;
std::atomic<bool> running{false};

uint32_t nextAt = FIRST_MS, watchedAt = 0;
uint32_t seenHere = 0;  // everything the unit held at the last check
uint32_t gameEdits = 0, gameEditsSent = 0;
int failures = 0;

uint32_t untilQuarterHour() { return (EVERY_SECS - time(nullptr) % EVERY_SECS) * 1000; }

uint32_t hashOfAll(const Values& v) {
  String s;
  for (int p = 0; p < PARTS; p++) s += v.text(p) + "|";
  return hashOf(s);
}

void loadSynced(Synced& out) {
  memset(&out, 0, sizeof out);
  Preferences p;
  if (!p.begin("cloud", true)) return;
  if (p.getBytesLength("synced") == sizeof out) p.getBytes("synced", &out, sizeof out);
  p.end();
}
void saveSynced(const Synced& v) {
  Synced old;
  loadSynced(old);
  if (memcmp(&old, &v, sizeof old) == 0) return;
  Preferences p;
  p.begin("cloud", false);
  p.putBytes("synced", &v, sizeof v);
  p.end();
}

// Whether somebody at the unit has changed the games since the last check.
// Kept through a restart. A game dropping off once it's over doesn't count, so
// that can't undo a game just added online.
bool gamesEdited() {
  Preferences p;
  if (!p.begin("cloud", true)) return false;
  bool e = p.getBool("games", false);
  p.end();
  return e;
}
void setGamesEdited(bool e) {
  if (gamesEdited() == e) return;
  Preferences p;
  p.begin("cloud", false);
  p.putBool("games", e);
  p.end();
}

// ---- signing in ----
String idToken, uid;  // only used by the task
uint32_t tokenUntil = 0;

bool signIn() {
  if (idToken.length() && (int32_t)(tokenUntil - millis()) > 0) return true;
  idToken = "";
  String refresh;
  {
    Preferences p;
    if (p.begin("cloud", true)) {
      refresh = p.getString("refresh", "");
      p.end();
    }
  }
  JsonDocument filter, doc;
  for (const char* k : {"idToken", "refreshToken", "localId", "expiresIn", "id_token", "refresh_token", "user_id",
                        "expires_in"})
    filter[k] = true;
  filter["error"]["message"] = true;
  int code;
  const bool isNew = refresh.isEmpty();
  if (isNew) {
    code = requestJson("POST", "https://identitytoolkit.googleapis.com/v1/accounts:signUp?key=" CLOUD_API_KEY,
                       CLOUD_ROOT_CAS, "", "application/json", "{\"returnSecureToken\":true}", doc, filter);
  } else {
    code = requestJson("POST", "https://securetoken.googleapis.com/v1/token?key=" CLOUD_API_KEY, CLOUD_ROOT_CAS, "",
                       "application/x-www-form-urlencoded", "grant_type=refresh_token&refresh_token=" + refresh, doc,
                       filter);
  }
  if (code != 200) {
    String why = doc["error"]["message"] | "";
    Serial.printf("[cloud] sign-in failed: %d %s\n", code, why.c_str());
    // Its account was deleted: start afresh next time. (Not if it was disabled.)
    if (!isNew && (why.startsWith("USER_NOT_FOUND") || why.startsWith("INVALID_REFRESH_TOKEN") ||
                   why.startsWith("TOKEN_EXPIRED"))) {
      Preferences p;
      p.begin("cloud", false);
      p.remove("refresh");
      p.end();
    }
    return false;
  }
  idToken = doc[isNew ? "idToken" : "id_token"] | "";
  uid = doc[isNew ? "localId" : "user_id"] | "";
  String next = doc[isNew ? "refreshToken" : "refresh_token"] | "";
  long secs = atol(doc[isNew ? "expiresIn" : "expires_in"] | "3600");
  tokenUntil = millis() + max(60L, secs - 300) * 1000;
  if (next.length() && next != refresh) {
    Preferences p;
    p.begin("cloud", false);
    p.putString("refresh", next);
    p.end();
  }
  return idToken.length() && uid.length();
}

// ---- Firestore's way of writing values ----
String textOf(JsonVariantConst v) {
  String s;
  if (v["stringValue"].is<const char*>()) s = v["stringValue"].as<const char*>();
  else if (!v["integerValue"].isNull()) s = v["integerValue"].as<String>();
  else if (!v["doubleValue"].isNull()) s = String((long)lroundf(v["doubleValue"].as<float>()));
  else if (!v["booleanValue"].isNull()) s = v["booleanValue"].as<bool>() ? "true" : "false";
  s.trim();
  return s;
}

std::vector<String> listOf(JsonVariantConst v, bool commas) {
  std::vector<String> out;
  if (!v["arrayValue"].isNull()) {
    for (JsonVariantConst x : v["arrayValue"]["values"].as<JsonArrayConst>()) {
      String s = textOf(x);
      if (s.length()) out.push_back(s);
    }
    return out;
  }
  // Made into plain text by accident: read it as a list.
  String s = textOf(v);
  while (s.length()) {
    int c = commas ? s.indexOf(',') : -1;
    String one = c < 0 ? s : s.substring(0, c);
    one.trim();
    if (one.length()) out.push_back(one);
    s = c < 0 ? String() : s.substring(c + 1);
  }
  return out;
}

void put(JsonObject fields, const Values& v, int part) {
  if (part == NAME) fields["name"]["stringValue"] = v.name;
  if (part == TEAMS || part == GAMES) {
    JsonArray a = fields[PART_NAMES[part]]["arrayValue"]["values"].to<JsonArray>();
    for (const String& s : part == TEAMS ? v.teams : v.games) a.add<JsonObject>()["stringValue"] = s;
  }
  if (part == SETTINGS) {
    JsonObject m = fields["settings"]["mapValue"]["fields"].to<JsonObject>();
    for (int k = 0; k < KEYS; k++) {
      if (k == DELAY || k == BRIGHT) m[KEY_NAMES[k]]["integerValue"] = v.settings[k];
      else if (k == NIGHT) m[KEY_NAMES[k]]["booleanValue"] = v.settings[k] == "true";
      else m[KEY_NAMES[k]]["stringValue"] = v.settings[k];
    }
  }
}

// ---- reading what was typed ----
String lower(String s) {
  s.trim();
  s.toLowerCase();
  return s;
}

void complain(String& message, const String& problem) {
  if (message.length() + problem.length() > 400) return;
  if (message.length()) message += ". ";
  message += problem;
}

// Takes "NFL:" or "College:" off the front. 1, 0, or -1 if there's neither.
int takeLeague(String& s) {
  int c = s.indexOf(':');
  if (c < 0) return -1;
  String l = lower(s.substring(0, c));
  int nfl = l == "nfl" ? 1 : l.startsWith("college") || l == "cfb" || l == "ncaa" ? 0 : -1;
  if (nfl >= 0) {
    s = s.substring(c + 1);
    s.trim();
  }
  return nfl;
}

// These return false if ESPN couldn't be reached: try it all again later.
bool readTeams(Job& j, const std::vector<String>& typed, String& message) {
  for (const String& entry : typed) {
    if (j.newFavs.count >= MAX_FAVS) {
      complain(message, "Only " + String(MAX_FAVS) + " teams fit");
      break;
    }
    bool have = false;
    for (int i = 0; i < j.favs.count && !have; i++) {
      const Fav& f = j.favs.items[i];
      if (lower(teamText(f)) == lower(entry)) have = true, j.newFavs.add(f.kind, f.id, f.abbr, f.name);
    }
    if (have) continue;
    String l = lower(entry);
    if (l == "cfp" || l.startsWith("college football playoff")) {
      j.newFavs.add(FavKind::Cfp, "cfp", "CFP", "CFP");
      continue;
    }
    if (l.startsWith("nfl playoff") || l.startsWith("nfl: playoff")) {
      j.newFavs.add(FavKind::NflPlayoffs, "nflpo", "NFL", "NFL Playoffs");
      continue;
    }
    String team = entry, problem;
    int nfl = takeLeague(team);
    TeamEntry t;
    if (!findTeam(team, nfl, t, problem)) return false;
    if (problem.length()) complain(message, problem);
    else j.newFavs.add(nfl ? FavKind::NflTeam : FavKind::CfbTeam, t.id.c_str(), t.abbr.c_str(), t.name.c_str());
  }
  if (j.newFavs.count == 0) {
    j.newFavs = j.favs;
    complain(message, "A display needs at least one team, so the old ones were kept");
  }
  return true;
}

bool readGame(Job& j, const String& entry, NewGame& g, String& problem) {
  String s = entry;
  g.first = lower(s).indexOf("first") >= 0;
  int comma = s.indexOf(',');  // the date and "show first" come after it
  if (comma >= 0) s = s.substring(0, comma);
  s.trim();
  for (size_t i = 0; i < j.here.games.size(); i++) {
    String old = j.here.games[i];
    if (lower(old.substring(0, old.indexOf(','))) == lower(s)) {
      g.existing = i;
      return true;
    }
  }
  int nfl = takeLeague(s);
  String other, l = lower(s);
  for (const char* sep : {" @ ", " vs. ", " vs ", " at ", " v "}) {
    int at = l.indexOf(sep);
    if (at < 0) continue;
    other = s.substring(at + strlen(sep));
    other.trim();
    s = s.substring(0, at);
    s.trim();
    break;
  }
  TeamEntry a, b;
  if (!findTeam(s, nfl, a, problem)) return false;
  if (problem.length()) return true;
  if (other.length()) {
    if (!findTeam(other, nfl, b, problem)) return false;
    if (problem.length()) return true;
  }
  Fav f;
  f.kind = nfl ? FavKind::NflTeam : FavKind::CfbTeam;
  strlcpy(f.id, a.id.c_str(), sizeof f.id);
  FavData d;
  if (!fetchFavData(f, d)) return false;
  const Game& n = d.game;
  if (!n.valid || n.eventId.isEmpty() || n.state == "post") {
    problem = a.name + " have no game coming up";
    return true;
  }
  if (b.id.length() && b.id != n.home.id && b.id != n.away.id) {
    problem = "The next " + a.name + " game is " + n.away.abbr + " @ " + n.home.abbr + ", not one against " + b.name;
    return true;
  }
  for (const FavGame& fg : j.favGames) {
    if (fg.game.eventId == n.eventId) {
      problem = n.away.abbr + " @ " + n.home.abbr + " already shows, because " + fg.name + " is one of the teams";
      return true;
    }
  }
  g.entry.league = n.league;
  g.entry.eventId = n.eventId;
  g.entry.away = n.away.abbr;
  g.entry.home = n.home.abbr;
  g.entry.start = n.start;
  return true;
}

// Whether the unit wrote this one ("..., Sat Jan 2"). If it can't be found any
// more, the game is simply over.
bool hasDate(const String& entry) {
  int c = entry.indexOf(", ");
  if (c < 0) return false;
  String day = lower(entry.substring(c + 2)).substring(0, 4);
  for (const char* d : {"sun ", "mon ", "tue ", "wed ", "thu ", "fri ", "sat "})
    if (day == d) return true;
  return false;
}

bool readGames(Job& j, const std::vector<String>& typed, String& message) {
  for (const String& entry : typed) {
    if ((int)j.newGames.size() >= picks::MAX_PICKS) {
      complain(message, "Only " + String(picks::MAX_PICKS) + " games fit");
      break;
    }
    NewGame g;
    String problem;
    if (!readGame(j, entry, g, problem)) return false;
    bool twice = false;
    for (const NewGame& o : j.newGames)
      twice |= g.existing >= 0 ? o.existing == g.existing : o.existing < 0 && o.entry.eventId == g.entry.eventId;
    if (problem.length() && !hasDate(entry)) complain(message, problem);
    if (!problem.length() && !twice) j.newGames.push_back(g);
  }
  return true;
}

int hourOf(const String& typed) {  // "11 PM", "11pm", "23", "11:00 pm"
  String s = lower(typed);
  if (s.isEmpty() || !isdigit((unsigned char)s[0])) return -1;
  int h = s.toInt();
  bool pm = s.endsWith("pm"), am = s.endsWith("am");
  if (pm || am) return h < 1 || h > 12 ? -1 : h % 12 + (pm ? 12 : 0);
  return h > 23 ? -1 : h;
}

void readSettings(Job& j, const String typed[KEYS], String& message) {
  UnitSettings& s = j.newSettings;
  s = j.settings;
  for (int k = 0; k < KEYS; k++) {
    if (typed[k].isEmpty() || typed[k] == j.here.settings[k]) continue;
    const String t = lower(typed[k]);
    const bool number = isdigit((unsigned char)t[0]);
    String choices;
    bool ok = false;
    switch (k) {
      case TZ:
        for (int i = 0; i < TIMEZONE_COUNT; i++) {
          if (t == lower(TIMEZONES[i].label)) s.tz = i, ok = true;
          choices += String(i ? ", " : "") + TIMEZONES[i].label;
        }
        break;
      case DELAY:
        choices = "0 to 300 (seconds)";
        if ((ok = number && t.toInt() <= 300)) s.delay = t.toInt();
        break;
      case BRIGHT:
        choices = "25, 50, 75 or 100";
        for (int i = 0; i < night::DAY_LEVEL_COUNT; i++)
          if (number && t.toInt() == BRIGHTNESS[i]) s.night.day = i, ok = true;
        break;
      case NIGHT:
        choices = "true or false";
        ok = t == "true" || t == "false" || t == "on" || t == "off";
        if (ok) s.night.on = t == "true" || t == "on";
        break;
      case FROM:
      case TO: {
        choices = "an hour, like 11 PM";
        int h = hourOf(t);
        if ((ok = h >= 0)) (k == FROM ? s.night.from : s.night.to) = h;
        break;
      }
      case LIGHTS:
        choices = "Off or Faint";
        ok = t == "off" || t == "faint";
        if (ok) s.night.faint = t == "faint";
        break;
      case SCREEN:
        choices = "Off, Dim, Low or Day";
        for (int i = 0; i < 4; i++)
          if (t == lower(SCREENS[i])) s.night.screen = (night::Screen)i, ok = true;
        break;
    }
    if (!ok) complain(message, String(KEY_NAMES[k]) + " can't be \"" + typed[k] + "\". Use " + choices);
  }
}

String readName(const String& typed) {
  String out;
  for (size_t i = 0; i < typed.length() && out.length() < MAX_NAME; i++)
    if (typed[i] >= ' ' && typed[i] < 127) out += typed[i];  // what the screen's font has
  out.trim();
  return out;
}

String nowUtc() {
  time_t t = time(nullptr);
  struct tm k;
  gmtime_r(&t, &k);
  char b[24];
  strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%SZ", &k);
  return b;
}

// ---- the check itself ----
bool check(Job& j) {
  if (!signIn()) return false;
  const String url = DOCS + uid;

  JsonDocument filter, doc;
  filter["updateTime"] = true;
  filter["error"]["status"] = true;
  for (const char* f : PART_NAMES) filter["fields"][f] = true;
  int code = requestJson("GET", url, CLOUD_ROOT_CAS, idToken, "", "", doc, filter);
  if (code == 401) idToken = "";  // sign in again next time
  const bool exists = code == 200;
  if (!exists && code != 404) return false;

  Values there;
  bool has[PARTS];
  JsonVariantConst f = doc["fields"];
  for (int p = 0; p < PARTS; p++) has[p] = exists && !f[PART_NAMES[p]].isNull();
  there.name = textOf(f["name"]);
  there.teams = listOf(f["teams"], true);
  there.games = listOf(f["games"], false);
  for (int k = 0; k < KEYS; k++) there.settings[k] = textOf(f["settings"]["mapValue"]["fields"][KEY_NAMES[k]]);
  const String version = doc["updateTime"] | "";
  doc.clear();

  // Edited online since both sides last agreed: the unit takes it over. Unless
  // it was also changed on the unit, which wins: nobody there should see what
  // they just chose disappear. Any other difference is sent to the document.
  bool send[PARTS] = {}, edited = false;
  String message;
  for (int p = 0; p < PARTS; p++) {
    const String mine = j.here.text(p), theirs = there.text(p);
    const uint32_t h = hashOf(theirs);
    const bool theirEdit = has[p] && h != j.synced.there[p];
    const bool myEdit = p == GAMES ? j.gamesEdited : hashOf(mine) != j.synced.here[p];
    if (has[p] && mine == theirs) {
      j.synced.here[p] = j.synced.there[p] = h;
    } else if (theirEdit && !myEdit) {
      j.changed[p] = edited = true;
      j.taken[p] = h;
    } else {
      send[p] = true;
      if (theirEdit) {
        edited = true;
        complain(message, String("The ") + PART_NAMES[p] + (p == NAME ? " was" : " were") + " changed on the unit too, so its version was kept");
      }
    }
  }

  if (j.changed[NAME]) j.newName = readName(there.name);
  if (j.changed[SETTINGS]) readSettings(j, there.settings, message);
  if (j.changed[TEAMS] && !readTeams(j, there.teams, message)) return false;
  if (j.changed[GAMES] && !readGames(j, there.games, message)) return false;

  JsonDocument out;
  JsonObject fields = out["fields"].to<JsonObject>();
  String to = url + "?mask.fieldPaths=version";  // what comes back
  auto field = [&](const char* k) {
    to += String("&updateMask.fieldPaths=") + k;
    return fields[k].to<JsonObject>();
  };
  for (int p = 0; p < PARTS; p++) {
    if (!send[p]) continue;
    field(PART_NAMES[p]);
    put(fields, j.here, p);
  }
  field("version")["integerValue"] = String(ota::version());
  field("chipId")["stringValue"] = chipId();
  field("lastSeen")["timestampValue"] = nowUtc();
  field("freeSpace")["stringValue"] = String(logosFreeKb()) + " KB";
  if (edited || !exists) field("message")["stringValue"] = message.length() ? message : String("OK");
  // Only if nobody has changed it since it was read a moment ago.
  if (exists) {
    String v = version;
    v.replace(":", "%3A");
    to += "&currentDocument.updateTime=" + v;
  } else {
    to += "&currentDocument.exists=false";
  }
  String body;
  serializeJson(out, body);
  out.clear();
  filter.clear();
  filter["error"]["status"] = true;
  code = requestJson("PATCH", to, CLOUD_ROOT_CAS, idToken, "application/json", body, doc, filter);
  if (code != 200) {
    String why = doc["error"]["status"] | "";
    j.again = why == "FAILED_PRECONDITION" || why == "ALREADY_EXISTS";
    return false;
  }
  for (int p = 0; p < PARTS; p++)
    if (send[p]) j.synced.here[p] = j.synced.there[p] = hashOf(j.here.text(p));
  return true;
}

void task(void*) {
  {
    NetForeground fg;  // no spinner: the main loop is drawing meanwhile
    job->ok = check(*job);
    Serial.printf("[cloud] check %s, heap %u, stack spare %u\n", job->ok ? "ok" : "FAILED", ESP.getFreeHeap(),
                  (unsigned)uxTaskGetStackHighWaterMark(nullptr));
  }
  running = false;
  vTaskDelete(nullptr);
}

// ---- back in the main loop ----
void finish(TFT_eSPI& tft, Favs& favs, Job& j) {
  if (!j.ok) {
    int n = sizeof RETRY_MS / sizeof RETRY_MS[0];
    nextAt = millis() + (j.again ? SOON_MS : RETRY_MS[min(failures, n - 1)]);
    if (!j.again) failures++;
    return;
  }
  failures = 0;
  nextAt = millis() + untilQuarterHour();

  bool any = false;
  for (bool c : j.changed) any |= c;
  if (any) {
    nextAt = millis() + SOON_MS;  // to send back how it's now set
    const Values now = valuesNow(favs);
    for (int p = 0; p < PARTS; p++)
      if (now.text(p) != j.here.text(p)) return;  // changed here meanwhile: look again
  }
  if (gameEdits == gameEditsSent) setGamesEdited(false);
  if (!any) {
    saveSynced(j.synced);
    return;
  }

  Serial.printf("[cloud] edited online:%s%s%s%s\n", j.changed[NAME] ? " name" : "", j.changed[TEAMS] ? " teams" : "",
                j.changed[GAMES] ? " games" : "", j.changed[SETTINGS] ? " settings" : "");
  if (j.changed[NAME]) setName(j.newName);
  if (j.changed[SETTINGS]) {
    saveTzIndex(j.newSettings.tz);
    applyTimezone();
    saveTvDelay(j.newSettings.delay);
    night::save(j.newSettings.night);
  }
  if (j.changed[GAMES]) {
    std::vector<picks::Entry> list;
    for (NewGame& g : j.newGames) {
      picks::Entry e = g.existing >= 0 ? picks::all()[g.existing] : g.entry;
      e.aboveFavs = g.first;
      list.push_back(e);
    }
    picks::replace(list);
  }
  if (j.changed[TEAMS]) {
    favs = j.newFavs;
    saveFavs(favs);
  }
  const Values after = valuesNow(favs);
  for (int p = 0; p < PARTS; p++)
    if (j.changed[p]) j.synced.there[p] = j.taken[p], j.synced.here[p] = hashOf(after.text(p));
  saveSynced(j.synced);

  if (j.changed[TEAMS]) {
    dashboardReload(tft, favs);  // gets the new games too
  } else if (j.changed[GAMES] || j.changed[SETTINGS]) {
    dashboardResume(tft);
  }
}

}  // namespace

String chipId() {
  uint64_t mac = ESP.getEfuseMac();  // first byte lowest
  char b[13];
  for (int i = 0; i < 6; i++) snprintf(b + i * 2, 3, "%02X", (unsigned)(mac >> (i * 8)) & 0xFF);
  return b;
}

String name() {
  String n;
  Preferences p;
  if (p.begin("cloud", true)) {
    n = p.getString("name", "");
    p.end();
  }
  return n.length() ? n : "Display " + chipId().substring(8);
}

void setName(const String& n) {
  String s = readName(n);
  if (s == name()) return;
  Preferences p;
  p.begin("cloud", false);
  p.putString("name", s);
  p.end();
}

void gamesChanged() {
  gameEdits++;
  setGamesEdited(true);
}

void tick(TFT_eSPI& tft, Favs& favs) {
  if (running) return;
  if (job) {
    Job* j = job;
    job = nullptr;
    finish(tft, favs, *j);
    delete j;
    return;
  }
  if (sizeof(CLOUD_API_KEY) <= 1) return;
  if (failures == 0 && seenHere && millis() - watchedAt >= WATCH_MS) {
    watchedAt = millis();
    if ((hashOfAll(valuesNow(favs)) | 1) != seenHere) nextAt = millis();  // changed on the unit: save it
  }
  if ((int32_t)(millis() - nextAt) < 0) return;
  if (!timeIsSet() || !WiFi.isConnected() || ESP.getFreeHeap() < MIN_FREE || ESP.getMaxAllocHeap() < MIN_BLOCK) {
    nextAt = millis() + 10000;
    return;
  }
  job = new (std::nothrow) Job;
  if (!job) return;
  job->here = valuesNow(favs);
  job->favs = favs;
  job->settings = currentSettings();
  job->favGames = dashboardFavGames();
  loadSynced(job->synced);
  job->gamesEdited = gamesEdited();
  gameEditsSent = gameEdits;
  seenHere = hashOfAll(job->here) | 1;
  running = true;
  // Core 0, next to the Wi-Fi: the screen and the lights run on core 1.
  if (xTaskCreatePinnedToCore(task, "cloud", 12288, nullptr, 1, nullptr, 0) != pdPASS) {
    running = false;
    delete job;
    job = nullptr;
    nextAt = millis() + 60000;
  }
}

}  // namespace cloud
