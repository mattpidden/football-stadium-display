#include "live.h"
#include "kickoff.h"

#include <deque>

#include "leds.h"
#include "fx.h"
#include "logos.h"
#include "teams.h"
#include "time_util.h"
#include "touch.h"
#include "ui.h"

namespace live {
namespace {

// ------------------------------------------------------------- layout --
//  0..38    header: event label | quarter + clock | TV, gear
// Each region clears exactly its own band, so redrawing one never leaves
// pieces of another behind.
//  40..164  scoreboard: logo, name, score, timeouts, possession
//  165..265 down & distance, big (the stadium model's LEDs show the field)
//  266..283 win probability
//  284..319 last play
constexpr int HDR_H = 38;
const Rect GEAR{440, 0, 40, 38};
// Taps anywhere in the top-right corner open Settings (the corner is where
// resistive touch is least accurate, so the icon alone is a small target).
const Rect GEAR_TAP{396, 0, 84, 64};
const Rect CLOSE{14, 14, 44, 40};

const uint16_t BALL = rgb(150, 85, 40), TIMEOUT_ON = rgb(255, 200, 40);

// ESPN tags every play with the team that has the ball, even the other team's
// timeout ("Timeout Tennessee" arrives tagged as Iowa). So for timeouts, read
// the team from the text: "Timeout Tennessee, clock 08:03" (college) or
// "Timeout #2 by SF at 01:00" (NFL). Returns the team id, or "" if unclear.
bool hasWord(const String& text, const String& word) {
  if (word.isEmpty()) return false;
  for (int i = text.indexOf(word); i >= 0; i = text.indexOf(word, i + 1)) {
    int e = i + word.length();
    bool startOk = i == 0 || !isalnum(text[i - 1]);
    bool endOk = e >= (int)text.length() || !isalnum(text[e]);
    if (startOk && endOk) return true;
  }
  return false;
}

String teamNamedIn(const String& text, const LiveData& d) {
  String x = text;
  x.toLowerCase();
  int best[2] = {0, 0};  // longest name/abbreviation found, per team
  const LiveTeam* teams[2] = {&d.away, &d.home};
  for (int i = 0; i < 2; i++) {
    for (String w : {teams[i]->name, teams[i]->abbr}) {
      w.toLowerCase();
      if (hasWord(x, w)) best[i] = max(best[i], (int)w.length());
    }
  }
  if (best[0] == best[1]) return "";  // neither, or ambiguous
  return best[0] > best[1] ? d.away.id : d.home.id;
}

String timeoutTeam(const LiveData& d) {
  String id = teamNamedIn(d.lastPlayText, d);
  return id.length() ? id : d.lastPlayTeam;
}

String periodName(int p) {
  switch (p) {
    case 1: return "1ST";
    case 2: return "2ND";
    case 3: return "3RD";
    case 4: return "4TH";
    case 5: return "OT";
    default: return p > 5 ? String(p - 4) + "OT" : "";
  }
}

// The running game clock ("4:21"), when the controller is ticking it between
// polls; empty = show ESPN's clock as is.
String clockShown;
String clockEvent;  // the game clockShown belongs to (not the preview's)

String headerCenter(const LiveData& d) {
  if (d.state == "post") return "FINAL";
  if (d.state == "pre") return "PREGAME";
  if (d.statusName == "STATUS_HALFTIME") return "HALFTIME";
  if (d.statusName == "STATUS_END_PERIOD") return "END OF " + periodName(d.period);
  bool ticking = clockShown.length() && d.eventId == clockEvent;
  return periodName(d.period) + "   " + (ticking ? clockShown : d.clock);
}

void drawFootball(TFT_eSPI& tft, int cx, int cy, int rx, int ry, uint16_t bg) {
  tft.fillEllipse(cx, cy, rx, ry, BALL);
  tft.drawFastHLine(cx - rx / 2, cy, rx, TFT_WHITE);
  for (int i = -1; i <= 1; i++) tft.drawFastVLine(cx + i * rx / 4, cy - 1, 3, TFT_WHITE);
  (void)bg;
}

struct Memo {
  String header, center, away, home, sit, wp, play;
} memo;

void drawHeaderBar(TFT_eSPI& tft, const LiveData& d) {
  tft.fillRect(0, 0, SCREEN_W, HDR_H, col::panel);
  String label = d.label;
  label.toUpperCase();
  tft.setTextDatum(ML_DATUM);
  tft.setTextColor(col::muted, col::panel);
  tft.drawString(fitText(tft, label, 130, 2), 10, HDR_H / 2, 2);
  tft.setTextDatum(MR_DATUM);
  tft.setTextColor(col::muted, col::panel);
  tft.drawString(fitText(tft, d.tv, 80, 2), GEAR.x - 4, HDR_H / 2, 2);
  drawGearIcon(tft, GEAR.x + 20, HDR_H / 2, col::panel);
}

// Quarter + clock, redrawn on its own so the ticking clock doesn't flicker
// the rest of the header.
void drawHeaderCenter(TFT_eSPI& tft, const LiveData& d) {
  tft.fillRect(146, 0, 188, HDR_H, col::panel);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(d.state == "in" ? col::text : col::gold, col::panel);
  tft.drawString(headerCenter(d), SCREEN_W / 2, HDR_H / 2 + 1, 4);
}

void drawTeamBlock(TFT_eSPI& tft, const LiveData& d, bool home) {
  const LiveTeam& t = home ? d.home : d.away;
  int x0 = home ? SCREEN_W / 2 : 0;
  tft.fillRect(x0, HDR_H + 2, SCREEN_W / 2, 125, col::bg);  // to y 164

  int logoX = home ? SCREEN_W - 106 : 10;
  drawLogo(tft, t.logo, logoX, 46, 96, t.abbr, true);  // straight on the background
  int tx = home ? SCREEN_W - 114 : 114;
  uint8_t datum = home ? TR_DATUM : TL_DATUM;

  // College ranking as a gold badge on the logo's top corner.
  if (t.rank) {
    Rect badge{(int16_t)(home ? logoX + 96 - 36 : logoX), 42, 36, 20};
    drawButton(tft, badge, ("#" + String(t.rank)).c_str(), col::gold, TFT_BLACK, 2);
  }
  // Name: big font if it fits, else the smaller one (e.g. "Texas Tech").
  tft.setTextDatum(datum);
  tft.setTextColor(col::text, col::bg);
  if (tft.textWidth(t.name, 4) <= 122) tft.drawString(t.name, tx, 48, 4);
  else tft.drawString(fitText(tft, t.name, 122, 2), tx, 53, 2);

  String sc(t.score);
  tft.drawString(sc, tx, 78, 7);
  int sw = tft.textWidth(sc, 7);

  bool ball = d.state == "in" && d.hasSit && d.possession == t.id;
  if (ball) drawFootball(tft, home ? tx - sw - 20 : tx + sw + 20, 104, 11, 7, col::bg);

  if (t.timeouts >= 0) {
    const int w = 18, gap = 6;
    for (int i = 0; i < 3; i++) {
      int bx = home ? tx - (i + 1) * (w + gap) + gap : tx + i * (w + gap);
      tft.fillRoundRect(bx, 136, w, 6, 3, i < t.timeouts ? TIMEOUT_ON : col::panelHi);
    }
  }
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(col::muted, col::bg);
  tft.drawString(t.record, logoX + 48, 156, 2);
}

// Down & distance in big stadium type, with a 3D shadow in the colour of the
// team with the ball: "3RD & 6", and underneath "BALL ON TTU 40".
// Why play has stopped, from the last thing ESPN logged: "TIMEOUT IOWA",
// "TV TIMEOUT", "FLAG ON THE PLAY"... Empty if nothing special. `shadow` is
// the colour for the 3D text's shadow.
String stoppageReason(const LiveData& d, uint16_t& shadow) {
  String t = d.lastPlayType, x = d.lastPlayText;
  t.toLowerCase();
  x.toLowerCase();
  // Timeouts: whoever the text names. Anything else (a touchdown): the
  // team with the ball, which ESPN keeps on the scoring team for the kick.
  String who = t.indexOf("timeout") >= 0 ? timeoutTeam(d)
               : d.possession.length() ? d.possession : d.lastPlayTeam;
  const LiveTeam* team = who == d.home.id ? &d.home : who == d.away.id ? &d.away : nullptr;
  shadow = col::panelHi;
  if (d.statusName == "STATUS_END_PERIOD" || t.indexOf("end period") >= 0 ||
      t.indexOf("end of") >= 0) {
    return "END OF THE " + periodName(d.period);
  }
  if (t.indexOf("two-minute") >= 0 || x.indexOf("two-minute warning") >= 0) {
    shadow = col::gold;
    return "TWO-MINUTE WARNING";
  }
  if (x.indexOf("injur") >= 0) return "INJURY TIMEOUT";
  if (x.indexOf("review") >= 0 || x.indexOf("challenge") >= 0) return "UNDER REVIEW";
  if (t.indexOf("official timeout") >= 0) {
    shadow = col::gold;
    return "TV TIMEOUT";
  }
  if (t.indexOf("timeout") >= 0) {
    if (team) shadow = fx::vivid(*team);
    return team ? "TIMEOUT " + team->abbr : String("TIMEOUT");
  }
  if (t.indexOf("penalty") >= 0) {
    shadow = rgb(255, 214, 0);  // flag yellow
    return "FLAG ON THE PLAY";
  }
  if (t.indexOf("touchdown") >= 0) {
    if (team) shadow = fx::vivid(*team);
    return team ? "TOUCHDOWN " + team->abbr : String("TOUCHDOWN");
  }
  if (t.indexOf("kickoff") >= 0 || t.indexOf("field goal good") >= 0 || d.possession.isEmpty()) {
    return "KICKOFF";
  }
  return "";
}

// While play is stopped there's room for the betting line, and who's covering
// it: "HOU +3.5 COVERING  -  O/U 40.5".
String againstTheLine(const LiveData& d) {
  odds::Standing st = odds::standing(d.odds, d.away.abbr, d.away.score, d.home.abbr, d.home.score);
  String s = d.odds.line;
  if (s.length() && st.points > 0 && st.side) s = st.team + " COVERING";
  if (d.odds.total > 0) s += (s.length() ? "  -  O/U " : "O/U ") + odds::points(d.odds.total);
  return s;
}

void drawSituation(TFT_eSPI& tft, const LiveData& d) {
  tft.fillRect(0, 165, SCREEN_W, 101, col::bg);  // to y 265
  if (d.state != "in") return;
  uint16_t reasonShadow;
  String reason = stoppageReason(d, reasonShadow);
  bool live = d.hasSit && d.downDist.length();
  if (!live) {
    // No down & distance: the reason play has stopped, big.
    if (reason.length()) {
      bool flag = reason == "FLAG ON THE PLAY";
      String line = againstTheLine(d);
      fx::bigText(tft, reason, SCREEN_W / 2, line.length() ? 198 : 206, SCREEN_W - 30, flag ? reasonShadow : TFT_WHITE,
                  3, flag ? TFT_BLACK : reasonShadow);
      if (line.length()) drawCentered(tft, fitText(tft, line, 460, 4), 253, 4, col::muted, col::bg);
    }
    return;
  }
  // "3rd & 6 at TTU 40" -> "3RD & 6" / "TTU 40"
  String dd = d.downDist, spot;
  int at = dd.indexOf(" at ");
  if (at > 0) {
    spot = dd.substring(at + 4);
    dd = dd.substring(0, at);
  }
  dd.toUpperCase();
  spot.toUpperCase();
  const LiveTeam* off = d.possession == d.home.id ? &d.home : d.possession == d.away.id ? &d.away : nullptr;
  uint16_t shadow = off ? fx::vivid(*off) : col::panelHi;
  // Anton 72 centred at y 198 covers about y 167..240 including the shadow.
  fx::bigText(tft, dd, SCREEN_W / 2, 198, SCREEN_W - 40, TFT_WHITE, 3, shadow);
  // A stoppage with the down still known: "TIMEOUT IOWA  -  BALL ON IOWA 25".
  String sub = spot.length() ? "BALL ON " + spot : String("");
  if (reason.length() && reason != "KICKOFF") sub = reason + (sub.length() ? "  -  " + sub : "");
  if (sub.length()) drawCentered(tft, fitText(tft, sub, d.redZone ? 270 : 440, 4), 252, 4, col::muted, col::bg);
  if (d.redZone) {
    drawButton(tft, Rect{12, 242, 84, 22}, "RED ZONE", col::live);
    drawButton(tft, Rect{SCREEN_W - 96, 242, 84, 22}, "RED ZONE", col::live);
  }
}

void drawWinProb(TFT_eSPI& tft, const LiveData& d) {
  tft.fillRect(0, 266, SCREEN_W, 18, col::bg);  // to y 283
  if (d.homeWinPct < 0 || d.state != "in") return;
  int homePct = (int)(d.homeWinPct * 100 + 0.5f), awayPct = 100 - homePct;
  const int bx = 120, bw = 240, by = 271;
  int aw = bw * awayPct / 100;
  uint16_t ac, hc;
  fx::teamPair(d, ac, hc);  // so two red teams don't blur into one bar
  tft.fillRect(bx, by, aw, 8, ac);
  tft.fillRect(bx + aw, by, bw - aw, 8, hc);
  tft.setTextColor(col::muted, col::bg);
  tft.setTextDatum(MR_DATUM);
  tft.drawString(d.away.abbr + " " + awayPct + "%", bx - 8, by + 4, 2);
  tft.setTextDatum(ML_DATUM);
  tft.drawString(String(homePct) + "% " + d.home.abbr, bx + bw + 8, by + 4, 2);
}

void drawLastPlay(TFT_eSPI& tft, const LiveData& d) {
  tft.fillRect(0, 284, SCREEN_W, SCREEN_H - 284, col::bg);
  drawWrapped(tft, d.lastPlayText, SCREEN_W / 2, 287, SCREEN_W - 24, 2, 16, 2, col::muted,
              col::bg);
}

String teamSig(const LiveData& d, const LiveTeam& t) {
  return t.name + t.score + "/" + t.timeouts + "/" + t.record + "/" + t.rank +
         (d.state == "in" && d.possession == t.id) + t.logo;
}

}  // namespace

// Stand LEDs while a game is on: each half of the stand in one team's colours.
static void standLights(const LiveData& d) {
  uint16_t a, h;
  fx::teamPair(d, a, h);
  leds::base(leds::Fx::Split, a, h);
  fieldLights(d);
}

// Stoppages (timeouts, flags, reviews, injuries...) often come with no down &
// distance from ESPN, but the line hasn't moved: keep showing the last one.
// These plays do change things, so the markers go until the next snap.
bool changesTheLine(const LiveData& d) {
  String t = d.lastPlayType + " " + d.lastPlayText;
  t.toLowerCase();
  for (const char* k : {"kickoff", "touchdown", "field goal", "extra point", "two-point", "safety",
                        "punt", "interception", "fumble", "end of half", "end of game", "end of regulation"})
    if (t.indexOf(k) >= 0) return true;
  return false;
}

void fieldLights(const LiveData& d) {
  static leds::FieldSit lastLine;
  static String lastEvent;
  static int lastPeriod = 0;
  leds::FieldSit s;
  bool homeBall = d.possession == d.home.id, awayBall = d.possession == d.away.id;
  // ESPN's yardLine counts from the home goal line (0) to the away one (100).
  // Home's goal line is at yard 110 on our field, away's at 10.
  if (d.state == "in" && d.hasSit && (homeBall || awayBall) && d.down >= 1 && d.yardLine >= 0 &&
      d.yardLine <= 100) {
    s.markers = true;
    s.ballDir = awayBall ? 1 : -1;
    s.scrimmage = 110 - d.yardLine;
    if (d.distance > 0) s.firstDown = constrain(s.scrimmage + s.ballDir * d.distance, 10.0f, 110.0f);
    lastLine = s, lastEvent = d.eventId, lastPeriod = d.period;
  } else if (d.state == "in" && d.statusName != "STATUS_HALFTIME" && lastLine.markers &&
             d.eventId == lastEvent && !changesTheLine(d) &&
             (d.period == lastPeriod || (d.period == lastPeriod + 1 && (d.period == 2 || d.period == 4)))) {
    s = lastLine;  // same drive, same quarter (or just into the 2nd / 4th): the line stands
  }
  leds::fieldGame(s);
}

void drawLiveScreen(TFT_eSPI& tft, const LiveData& d, bool full) {
  standLights(d);
  if (full) {
    tft.fillScreen(col::bg);
    memo = Memo();
  }
  String s;
  if ((s = d.label + d.tv) != memo.header) { drawHeaderBar(tft, d); memo.header = s; memo.center = ""; }
  if ((s = headerCenter(d) + d.state) != memo.center) { drawHeaderCenter(tft, d); memo.center = s; }
  if ((s = teamSig(d, d.away)) != memo.away) { drawTeamBlock(tft, d, false); memo.away = s; }
  if ((s = teamSig(d, d.home)) != memo.home) { drawTeamBlock(tft, d, true); memo.home = s; }
  s = d.downDist + d.redZone + d.state + d.statusName + d.possession + d.hasSit + d.period + d.lastPlayId +
      d.away.score + "-" + d.home.score + d.odds.any();
  if (s != memo.sit) { drawSituation(tft, d); memo.sit = s; }
  if ((s = String((int)(d.homeWinPct * 100)) + d.state) != memo.wp) { drawWinProb(tft, d); memo.wp = s; }
  if ((s = d.lastPlayText) != memo.play) { drawLastPlay(tft, d); memo.play = s; }
}

// --------------------------------------------------------- summary screen --
namespace {

void drawScoreStrip(TFT_eSPI& tft, const LiveData& d, int y) {
  drawLogo(tft, d.away.logo, 24, y, 40, d.away.abbr, true);
  drawLogo(tft, d.home.logo, SCREEN_W - 64, y, 40, d.home.abbr, true);
  tft.setTextColor(col::text, col::bg);
  tft.setTextDatum(ML_DATUM);
  tft.drawString(d.away.abbr, 74, y + 21, 4);
  tft.setTextDatum(MR_DATUM);
  tft.drawString(d.home.abbr, SCREEN_W - 74, y + 21, 4);
  tft.setTextDatum(MC_DATUM);
  tft.drawString(String(d.away.score), SCREEN_W / 2 - 60, y + 22, 7);
  tft.drawString(String(d.home.score), SCREEN_W / 2 + 60, y + 22, 7);
  tft.drawString("-", SCREEN_W / 2, y + 22, 4);
}

// Leading number of "231", "4-12", "17:32" (as seconds) for the bars.
float statValue(const String& s) {
  int colon = s.indexOf(':');
  if (colon > 0) return s.substring(0, colon).toInt() * 60 + s.substring(colon + 1).toInt();
  return s.toFloat();
}

void statsPage(TFT_eSPI& tft, const LiveData& d, const std::vector<StatLine>& stats) {
  if (stats.empty()) {
    drawCentered(tft, "Stats unavailable", 200, 4, col::muted, col::bg);
    return;
  }
  int n = min((int)stats.size(), 6);
  int y = 120;
  uint16_t ac, hc;
  fx::teamPair(d, ac, hc);
  for (int i = 0; i < n; i++, y += 31) {
    const StatLine& s = stats[i];
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(col::muted, col::bg);
    tft.drawString(s.label, SCREEN_W / 2, y + 6, 2);
    tft.setTextColor(col::text, col::bg);
    tft.drawString(s.away, 70, y + 12, 4);
    tft.drawString(s.home, SCREEN_W - 70, y + 12, 4);
    float a = statValue(s.away), h = statValue(s.home);
    const int bx = 150, bw = 180;
    if (a + h > 0 && s.away.indexOf('-') < 0) {
      int aw = (int)(bw * a / (a + h));
      tft.fillRect(bx, y + 18, aw, 6, ac);
      tft.fillRect(bx + aw, y + 18, bw - aw, 6, hc);
    } else {
      tft.fillRect(bx, y + 18, bw, 6, col::panelHi);
    }
  }
}

void leadersPage(TFT_eSPI& tft, const LiveData& d) {
  if (d.leaderCount == 0) {
    drawCentered(tft, "No leaders yet", 200, 4, col::muted, col::bg);
    return;
  }
  for (int i = 0; i < d.leaderCount; i++) {
    const Leader& l = d.leaders[i];
    const LiveTeam& t = l.teamId == d.home.id ? d.home : d.away;
    Rect r{12, (int16_t)(120 + i * 62), SCREEN_W - 24, 54};
    tft.fillRoundRect(r.x, r.y, r.w, r.h, 8, col::card);
    tft.fillRect(r.x, r.y + 8, 5, r.h - 16, fx::vivid(t));
    drawLogo(tft, t.logo, r.x + 14, r.y + 7, 40, t.abbr);
    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(col::muted, col::card);
    tft.drawString(l.stat, r.x + 64, r.y + 6, 2);
    tft.setTextColor(col::text, col::card);
    tft.drawString(fitText(tft, l.athlete, 160, 4), r.x + 64, r.y + 24, 4);
    tft.setTextDatum(MR_DATUM);
    tft.drawString(fitText(tft, l.value, 210, 2), r.x + r.w - 12, r.y + r.h / 2, 2);
  }
}

// Under the quarter scores: who's covering, and the points against the total.
void bettingStrip(TFT_eSPI& tft, const LiveData& d) {
  if (!d.odds.any()) return;
  const bool over = d.state == "post";
  odds::Standing st = odds::standing(d.odds, d.away.abbr, d.away.score, d.home.abbr, d.home.score);
  auto box = [&](int x, const String& label, const String& value) {
    tft.fillRoundRect(x, 252, 222, 46, 8, col::card);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(col::muted, col::card);
    tft.drawString(label, x + 111, 263, 2);
    tft.setTextColor(col::gold, col::card);
    tft.drawString(fitText(tft, value, 210, 4), x + 111, 284, 4);
  };
  if (d.odds.line.length())
    box(12, st.side ? (over ? "COVERED THE SPREAD" : "COVERING THE SPREAD") : "THE SPREAD",
        st.side ? st.team : String(over ? "Push" : "Dead level"));
  if (d.odds.total > 0) {
    String v = String(st.points) + " points";
    if (over) v += st.points > d.odds.total ? ": OVER" : st.points < d.odds.total ? ": UNDER" : ": push";
    else if (st.points > d.odds.total) v += ": OVER";  // already
    box(246, "OVER/UNDER " + odds::points(d.odds.total), v);
  }
}

void quartersPage(TFT_eSPI& tft, const LiveData& d) {
  int nq = max(4, (int)max(d.away.lines.size(), d.home.lines.size()));
  const int x0 = 130, cw = min(60, 280 / (nq + 1));
  int y = 140;
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(col::muted, col::bg);
  for (int q = 0; q < nq; q++) tft.drawString(q < 4 ? String(q + 1) : (q == 4 ? String("OT") : String(q - 3) + "OT"), x0 + q * cw + cw / 2, y, 2);
  tft.drawString("T", x0 + nq * cw + cw / 2, y, 2);
  for (int s = 0; s < 2; s++) {
    const LiveTeam& t = s ? d.home : d.away;
    int ry = y + 32 + s * 50;
    tft.fillRoundRect(12, ry - 20, SCREEN_W - 24, 42, 8, col::card);
    tft.fillRect(12, ry - 12, 5, 26, fx::vivid(t));
    tft.setTextDatum(ML_DATUM);
    tft.setTextColor(col::text, col::card);
    tft.drawString(t.abbr, 30, ry + 1, 4);
    tft.setTextDatum(MC_DATUM);
    for (int q = 0; q < nq; q++) {
      String v = q < (int)t.lines.size() ? String(t.lines[q]) : "-";
      tft.drawString(v, x0 + q * cw + cw / 2, ry + 1, 4);
    }
    tft.setTextColor(col::gold, col::card);
    tft.drawString(String(t.score), x0 + nq * cw + cw / 2, ry + 1, 4);
  }
  bettingStrip(tft, d);
}

}  // namespace

namespace {

void drawDots(TFT_eSPI& tft, int current, int count, int y) {
  for (int i = 0; i < count; i++) {
    tft.fillCircle(SCREEN_W / 2 - (count - 1) * 7 + i * 14, y, 3,
                   i == current ? col::text : col::panelHi);
  }
}

void summaryBody(TFT_eSPI& tft, const LiveData& d, const std::vector<StatLine>& stats,
                 const char* title, int content) {
  tft.fillScreen(col::bg);
  fx::bigText(tft, title, SCREEN_W / 2, 26, 300, col::gold, 0, TFT_BLACK, 1);
  drawGearIcon(tft, GEAR.x + 20, 20, col::bg);
  drawScoreStrip(tft, d, 56);
  switch (content) {
    case 0: statsPage(tft, d, stats); break;
    case 1: leadersPage(tft, d); break;
    default: quartersPage(tft, d); break;
  }
}

}  // namespace

void drawSummaryScreen(TFT_eSPI& tft, const LiveData& d, const std::vector<StatLine>& stats,
                       const char* title, int page) {
  int p = page % SUMMARY_PAGES;
  standLights(d);
  summaryBody(tft, d, stats, title, p);
  drawDots(tft, p, SUMMARY_PAGES, SCREEN_H - 8);
}

void drawRoundupPage(TFT_eSPI& tft, const LiveData& d, const std::vector<StatLine>& stats,
                     int page, const teams::Lore* winnerLore, int phase) {
  int p = page % ROUNDUP_PAGES;
  leds::base(leds::Fx::Marquee, rgb(255, 214, 90), 0, 140);  // like the bulbs on screen
  fieldLights(d);
  if (p > 0) {
    summaryBody(tft, d, stats, "FINAL", p - 1);
  } else {
    tft.fillScreen(col::bg);
    fx::marquee(tft, phase, col::bg);
    drawGearIcon(tft, GEAR.x + 10, 34, col::bg);
    fx::bigText(tft, "FINAL", SCREEN_W / 2, 38, 200, col::gold, 0, TFT_BLACK, 2);
    String label = d.label;
    label.toUpperCase();
    drawCentered(tft, fitText(tft, label, 300, 2), 64, 2, col::muted, col::bg);

    bool tie = d.home.score == d.away.score, homeWon = d.home.score > d.away.score;
    for (int x : {36, SCREEN_W - 36 - 96}) tft.fillRoundRect(x - 6, 74, 108, 108, 12, col::card);
    drawLogo(tft, d.away.logo, 36, 80, 96, d.away.abbr);
    drawLogo(tft, d.home.logo, SCREEN_W - 36 - 96, 80, 96, d.home.abbr);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(tie || !homeWon ? col::text : col::muted, col::bg);
    tft.drawString(String(d.away.score), SCREEN_W / 2 - 58, 128, 7);
    tft.setTextColor(tie || homeWon ? col::text : col::muted, col::bg);
    tft.drawString(String(d.home.score), SCREEN_W / 2 + 58, 128, 7);
    tft.setTextColor(col::muted, col::bg);
    tft.drawString("-", SCREEN_W / 2, 128, 4);

    if (tie) {
      fx::bigText(tft, "ALL SQUARE", SCREEN_W / 2, 212, 400, col::text, 3, TFT_BLACK, 1);
    } else {
      const LiveTeam& w = homeWon ? d.home : d.away;
      String name = w.name;
      name.toUpperCase();
      name += name.endsWith("S") ? " WIN!" : " WINS!";
      fx::bigText(tft, name, SCREEN_W / 2, 212, 420, fx::brighten(fx::vivid(w)), 3, TFT_BLACK, 1);
    }
    if (winnerLore && winnerLore->winLine && !tie) {
      drawCentered(tft, fitText(tft, winnerLore->winLine, 420, 4), 252, 4, col::gold, col::bg);
    } else {
      String v = odds::verdict(d.odds, d.away.score, d.home.score);
      if (v.length()) drawCentered(tft, fitText(tft, v, 420, 4), 252, 4, col::gold, col::bg);
    }
    String where = d.venue + (d.city.length() ? ", " + d.city : "");
    drawCentered(tft, fitText(tft, where, 400, 2), 278, 2, col::muted, col::bg);
  }
  // Close button (top left) and page dots.
  tft.fillCircle(CLOSE.x + 20, CLOSE.y + 18, 13, col::panelHi);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(col::text, col::panelHi);
  tft.drawString("X", CLOSE.x + 20, CLOSE.y + 19, 2);
  drawDots(tft, p, ROUNDUP_PAGES, p == 0 ? 296 : SCREEN_H - 8);
}

// ------------------------------------------------------------ controller --
namespace {

constexpr uint32_t POLL_MS = 10 * 1000;
constexpr uint32_t HALFTIME_POLL_MS = 20 * 1000;
constexpr uint32_t FINAL_HOLD_MS = 60 * 60 * 1000;  // post-game roundup
constexpr uint32_t BULB_MS = 140;
constexpr uint32_t PAGE_MS = 8 * 1000;

enum class Screen { Live, Halftime, Final };

const Favs* gFavs = nullptr;
bool isActive = false;
String eventId, league;
LiveData cur;
bool haveCur = false;
uint32_t lastOkPoll = 0, nextPoll = 0, finalAt = 0, pageAt = 0, bulbAt = 0;
int phase = 0;
Screen screen = Screen::Live;
std::vector<StatLine> stats;
int page = 0;
bool needsFull = true;
std::vector<String> welcomed, done;

// TV delay: fetched updates wait here until they're `delaySecs` old, so the
// screen (scores, animations, clock) stays in step with a TV that's behind.
struct Pending {
  uint32_t at;  // millis() when fetched
  LiveData d;
};
std::deque<Pending> pending;
int delaySecs = 0;

// Timeouts: ESPN's timeouts-left numbers are kept up to date for some games
// and stuck at 3/3 for others (seen in college). Once ESPN's numbers show
// they're being kept (one drops below 3), we use them. Until then we count the
// timeout plays ourselves (a catch-up list when we start following, then each
// new one from the live feed) and show the lower of the two.
std::vector<TimeoutPlay> timeoutsSeen;
bool timeoutsLoaded = false;
bool espnTimeoutsLive = false;

Odds line;  // the betting line at kickoff, which doesn't change
int lineTries = 0;  // left

// ESPN logs the two-minute warning as "Timeout <team>, clock 02:00".
bool isTwoMinuteWarning(const String& text, int period) {
  if (period != 2 && period != 4) return false;
  String x = text;
  x.toLowerCase();
  return x.indexOf("clock 02:00") >= 0 || x.indexOf("clock 2:00") >= 0 || x.indexOf("two-minute") >= 0;
}

int halfOf(int period) { return period <= 2 ? 1 : period <= 4 ? 2 : 0; }  // 0 = overtime

void fixTimeouts(LiveData& d) {
  if (!timeoutsLoaded) {
    timeoutsLoaded = true;  // one try; it's a big list
    fetchTimeoutPlays(d.league, d.eventId, timeoutsSeen);
    for (auto& t : timeoutsSeen) {  // ESPN's team tags can be wrong: trust the text
      String named = teamNamedIn(t.text, d);
      if (named.length()) t.teamId = named;
    }
  }
  int half = halfOf(d.period);
  auto below3 = [](int n) { return n >= 0 && n < 3; };
  if (half != 0 && (below3(d.home.timeouts) || below3(d.away.timeouts))) {
    if (!espnTimeoutsLive) Serial.println("[live] ESPN's timeout counts are live: using them");
    espnTimeoutsLive = true;
  }
  String caller = d.lastPlayType == "Timeout" && !isTwoMinuteWarning(d.lastPlayText, d.period)
                      ? timeoutTeam(d) : String("");
  if (caller.length() && d.lastPlayId.length()) {
    bool known = false;
    for (auto& t : timeoutsSeen) known |= t.id == d.lastPlayId;
    if (!known) {
      TimeoutPlay t;
      t.id = d.lastPlayId, t.teamId = caller, t.period = d.period;
      timeoutsSeen.push_back(t);
    }
  }
  if (half == 0 || espnTimeoutsLive) return;  // overtime has its own rules: trust ESPN
  for (LiveTeam* t : {&d.home, &d.away}) {
    if (t->timeouts < 0) continue;
    int used = 0;
    for (auto& x : timeoutsSeen)
      used += x.teamId == t->id && halfOf(x.period) == half && !isTwoMinuteWarning(x.text, x.period);
    t->timeouts = min(t->timeouts, max(0, 3 - used));
  }
}

// Keeps the last 16 games, so the list doesn't grow all season.
void remember(std::vector<String>& v, const String& s) {
  if (v.size() >= 16) v.erase(v.begin());
  v.push_back(s);
}

bool contains(const std::vector<String>& v, const String& s) {
  for (auto& x : v) if (x == s) return true;
  return false;
}

bool isFavTeam(const String& id, const String& lg) {
  for (int i = 0; i < gFavs->count; i++) {
    const Fav& f = gFavs->items[i];
    bool sameLeague = (f.kind == FavKind::NflTeam && lg == "nfl") ||
                      (f.kind == FavKind::CfbTeam && lg == "college-football");
    if (sameLeague && id == f.id) return true;
  }
  return false;
}

// Celebrate only our team's plays; if neither team is a favourite (e.g. a
// CFP game), celebrate both.
bool celebrates(const LiveData& d, bool home) {
  bool favInGame = isFavTeam(d.home.id, d.league) || isFavTeam(d.away.id, d.league);
  if (!favInGame) return true;
  return isFavTeam(home ? d.home.id : d.away.id, d.league);
}

// Team lore for one side, only when that side is one of our favourites.
const teams::Lore* loreFor(const LiveData& d, bool home) {
  const LiveTeam& t = home ? d.home : d.away;
  return isFavTeam(t.id, d.league) ? teams::find(d.league, t.id) : nullptr;
}

int clockSecs(const String& c) {
  int m = 0, s = 0;
  sscanf(c.c_str(), "%d:%d", &m, &s);
  return m * 60 + s;
}

// ---- running game clock ----
// ESPN only moves the clock when a play is logged. After a play that leaves
// the clock running, count down from the clock at the end of that play minus
// the real time since it happened (the play's wallclock, from the core API).
// The next poll re-syncs: a new play snaps to ESPN's clock, and if that play
// stopped the clock (incomplete pass, out of bounds, timeout...) it stops.
constexpr int MAX_RUN_SECS = 45;  // never run further than this past a play
String clockKey;                  // the poll data the current sync came from
bool clockRuns = false;
int anchorSecs = 0;
time_t anchorTime = 0;
String timedPlayId;
PlayTiming timing;

bool clockRunsAfter(const LiveData& d) {
  String t = d.lastPlayType, x = d.lastPlayText;
  t.toLowerCase();
  x.toLowerCase();
  bool inPlay = t == "rush" || t == "pass reception" || t == "sack" || t == "fumble recovery (own)";
  if (!inPlay) return false;  // incompletions, kicks, penalties, timeouts, scores...
  for (const char* stop : {"out of bounds", " ob ", "penalty", "timeout", "touchdown", "safety",
                           "two-minute", "injur"}) {
    if (x.indexOf(stop) >= 0) return false;
  }
  return true;
}

void syncClock(const LiveData& d) {
  String key = d.lastPlayId + "/" + d.clock + "/" + d.period + d.statusName;
  if (key == clockKey) return;  // same data as last poll: keep counting
  clockKey = key;
  clockRuns = false;
  clockShown = "";
  if (d.state != "in" || d.statusName != "STATUS_IN_PROGRESS" || !timeIsSet()) return;
  if (!clockRunsAfter(d)) return;
  int api = clockSecs(d.clock);
  if (api <= 0) return;
  time_t now = time(nullptr) - delaySecs;  // the moment the TV is showing
  anchorSecs = api;
  anchorTime = now;  // fallback: count from when we saw it
  if (d.lastPlayId.length() && d.lastPlayId != timedPlayId) {
    PlayTiming t;
    if (fetchPlayTiming(league, eventId, d.lastPlayId, t)) {
      timing = t;
      timedPlayId = d.lastPlayId;
    }
  }
  if (timedPlayId == d.lastPlayId && timing.period == d.period &&
      abs(timing.clockSecs - api) <= 1 && timing.wallclock <= now && now - timing.wallclock < 180) {
    anchorTime = timing.wallclock;
  }
  clockRuns = true;
  Serial.printf("[clock] running from %d s, play was %ld s ago\n", api, (long)(now - anchorTime));
}

String runningClock() {
  long el = constrain((long)(time(nullptr) - delaySecs - anchorTime), 0L, (long)MAX_RUN_SECS);
  int secs = max(0, anchorSecs - (int)el);
  char b[8];
  snprintf(b, sizeof(b), "%d:%02d", secs / 60, secs % 60);
  return b;
}

fx::ScoreKind classify(const LiveData& d, int delta) {
  String t = d.lastPlayType;
  t.toLowerCase();
  if (delta >= 6) {
    if (t.indexOf("interception") >= 0) return fx::ScoreKind::PickSix;
    if (t.indexOf("fumble") >= 0) return fx::ScoreKind::ScoopAndScore;
    if (t.indexOf("kickoff return") >= 0 || t.indexOf("punt return") >= 0)
      return fx::ScoreKind::ReturnTouchdown;
    return fx::ScoreKind::Touchdown;
  }
  if (delta == 3 || t.indexOf("field goal") >= 0) return fx::ScoreKind::FieldGoal;
  if (t.indexOf("safety") >= 0) return fx::ScoreKind::Safety;
  if (delta == 2) return fx::ScoreKind::TwoPoint;
  if (delta == 1) return fx::ScoreKind::ExtraPoint;
  return fx::ScoreKind::Other;
}

// ESPN logs a touchdown play a poll or so before the scoreboard's score
// catches up. For an offensive touchdown (the team with the ball scored) we
// celebrate the play straight away, then skip the score change when it lands.
String earlyTdPlay;   // the play already celebrated
bool earlyTdHome = false;
int earlyTdBase = -1;  // that team's score before it (-1: nothing pending)
uint32_t earlyTdAt = 0;  // when; forgotten after 3 min (e.g. overturned on review)

// 1 = home, 0 = away scored an offensive touchdown on the last play; -1 = no.
int offensiveTouchdown(const LiveData& d) {
  String t = d.lastPlayType;
  t.toLowerCase();
  if (!t.startsWith("passing touchdown") && !t.startsWith("rushing touchdown")) return -1;
  if (d.lastPlayTeam == d.home.id) return 1;
  if (d.lastPlayTeam == d.away.id) return 0;
  return -1;
}

// The other team scored: no screen animation, just the field LEDs - its drive
// replayed in its colour and its end zone pulsing (end zone only for a field
// goal). The away team attacks the yard-120 end.
void noticeScore(const LiveData& d, bool home, bool touchdown) {
  leds::fieldPlay(leds::FieldFx::Notice, fx::vivid(home ? d.home : d.away), 0, touchdown ? 1 : 0,
                  home ? -1 : 1);
}

// Compare two consecutive polls and play whatever happened in between (at
// most one animation per poll).
void detectEvents(TFT_eSPI& tft, const LiveData& prev, const LiveData& d) {
  if (d.lastPlayId.length() && d.lastPlayId != prev.lastPlayId && d.lastPlayId != earlyTdPlay) {
    int scorer = offensiveTouchdown(d);
    if (scorer >= 0) {
      bool home = scorer == 1;
      int before = home ? prev.home.score : prev.away.score;
      int now = home ? d.home.score : d.away.score;
      if (now - before < 6) {  // the play is in, the points aren't yet
        earlyTdPlay = d.lastPlayId, earlyTdHome = home, earlyTdBase = before, earlyTdAt = millis();
        Serial.printf("[live] touchdown play %s before the score: celebrating now\n", d.lastPlayId.c_str());
        if (!celebrates(d, home)) {
          noticeScore(d, home, true);
        } else {
          LiveData shown = d;  // with the 6 points the scoreboard hasn't added yet
          (home ? shown.home : shown.away).score = before + 6;
          fx::score(tft, classify(shown, 6), shown, home, loreFor(d, home));
          needsFull = true;
        }
        return;
      }
    }
  }
  for (int s = 0; s < 2; s++) {
    bool home = s == 1;
    int delta = home ? d.home.score - prev.home.score : d.away.score - prev.away.score;
    if (delta <= 0) continue;
    int nowScore = home ? d.home.score : d.away.score;
    if (earlyTdBase >= 0 && millis() - earlyTdAt > 3 * 60 * 1000UL) earlyTdBase = -1;
    if (earlyTdBase >= 0 && home == earlyTdHome && nowScore - earlyTdBase >= 6) {
      earlyTdBase = -1;  // the touchdown we already celebrated (maybe with the kick)
      return;
    }
    if (celebrates(d, home)) {
      fx::score(tft, classify(d, delta), d, home, loreFor(d, home));
      needsFull = true;
    } else if (delta >= 3) {  // touchdowns and field goals (not the extra point)
      noticeScore(d, home, delta >= 6);
    }
    return;  // the score explains the last play
  }

  // Start of the 4th quarter: four fingers up.
  if (prev.period < 4 && d.period == 4) {
    for (bool home : {true, false}) {
      const teams::Lore* l = loreFor(d, home);
      if (l && l->fourthQuarter) {
        fx::fourthQuarter(tft, home ? d.home : d.away, l->fourthQuarter);
        needsFull = true;
        return;
      }
    }
  }

  if (d.lastPlayId.isEmpty() || d.lastPlayId == prev.lastPlayId) return;
  String t = d.lastPlayType;
  t.toLowerCase();
  // Who these plays are good for. ESPN tags plays with the team that has the
  // ball, so: if the ball changed hands (interception, fumble recovery,
  // missed field goal) it's the team that has it now; if not (sack, block),
  // it's the defence.
  bool benefitHome;
  if (d.possession.length() && prev.possession.length() && d.possession != prev.possession)
    benefitHome = d.possession == d.home.id;
  else if (d.possession.length())
    benefitHome = d.possession != d.home.id;
  else
    benefitHome = d.lastPlayTeam != d.home.id;
  const uint16_t benefitColor = fx::vivid(benefitHome ? d.home : d.away);
  bool interception = t.indexOf("interception") >= 0;
  bool fumble = t.indexOf("fumble recovery (opponent)") >= 0 || t.indexOf("opp fumble recovery") >= 0;
  if (interception || fumble) {
    if (celebrates(d, benefitHome)) {
      fx::takeaway(tft, d, benefitHome, interception, loreFor(d, benefitHome));
      needsFull = true;
    }
    return;
  }
  // Turnover on downs: last poll was 4th down, and now the other team has
  // the ball without a kick (ESPN has no play type for it, the failed play is
  // just a "Pass Incompletion", "Rush"...).
  bool kick = t.indexOf("punt") >= 0 || t.indexOf("field goal") >= 0 || t.indexOf("kickoff") >= 0 ||
              t.indexOf("blocked") >= 0;
  if (!kick && prev.hasSit && d.hasSit && prev.down == 4 && prev.possession.length() &&
      d.possession.length() && d.possession != prev.possession && d.period == prev.period) {
    bool defenceHome = d.possession == d.home.id;
    if (celebrates(d, defenceHome)) {
      fx::turnoverOnDowns(tft, d, defenceHome);
      fx::defensiveStop(tft, defenceHome ? d.home : d.away, loreFor(d, defenceHome));
      needsFull = true;
    }
    return;
  }
  const char* hit = nullptr;
  if (t.indexOf("blocked") >= 0) hit = "BLOCKED!";
  else if (t == "sack") hit = "SACK!";
  if (hit) {
    if (celebrates(d, benefitHome)) {
      fx::banner(tft, hit, benefitColor, true);
      if (t == "sack")  // the Texans' bulls (not the Cougar paw: that's for takeaways)
        fx::defensiveStop(tft, benefitHome ? d.home : d.away, loreFor(d, benefitHome), true);
      needsFull = true;
    }
    return;
  }
  if (t.indexOf("field goal missed") >= 0 || t.indexOf("missed field goal") >= 0) {
    if (celebrates(d, benefitHome)) {
      fx::banner(tft, "NO GOOD!", benefitColor);
      needsFull = true;
    }
    return;
  }
  if (t.indexOf("two-minute") >= 0) {
    fx::banner(tft, "TWO-MINUTE WARNING", col::gold);
    needsFull = true;
    return;
  }

  // Team traditions on downs.
  if (!d.hasSit || !prev.hasSit || d.possession.isEmpty()) return;
  bool homeBall = d.possession == d.home.id;
  bool sameDrive = prev.possession == d.possession;
  const teams::Lore* offence = loreFor(d, homeBall);
  const teams::Lore* defence = loreFor(d, !homeBall);
  if (offence && offence->firstDownCall && sameDrive && d.down == 1) {
    // A new set of downs: from 2nd-4th down, or a big gain on 1st down (not
    // a 1st & 5 / 1st & 15 penalty re-spot).
    bool newSet = prev.down > 1 ||
                  (prev.down == 1 && d.yardLine != prev.yardLine &&
                   (d.distance == 10 || d.downDist.indexOf("Goal") >= 0));
    if (newSet) {
      fx::firstDown(tft, d, homeBall, *offence);
      needsFull = true;
      return;
    }
  }
  if (defence && defence->darkSideThirdDown && d.down == 3 && (prev.down != 3 || !sameDrive)) {
    fx::darkSide(tft, homeBall ? d.home : d.away);
    needsFull = true;
  }
}

void drawCurrent(TFT_eSPI& tft) {
  if (screen == Screen::Live) {
    drawLiveScreen(tft, cur, needsFull);
    needsFull = false;
  } else if (screen == Screen::Final) {
    bool homeWon = cur.home.score > cur.away.score;
    drawRoundupPage(tft, cur, stats, page, loreFor(cur, homeWon), phase);
  } else {
    drawSummaryScreen(tft, cur, stats, "HALFTIME", page);
  }
}

// Fetch the game and queue it (shown once the TV delay has passed).
void poll() {
  LiveData d;
  if (!fetchLive(league, eventId, d)) {
    nextPoll = millis() + 15000;
    return;
  }
  for (int size : {96, 40})
    for (bool onBg : {false, true}) {  // on cards / plates, and straight on the background
      ensureLogo(d.away.logo, size, onBg);
      ensureLogo(d.home.logo, size, onBg);
    }
  bool half = d.statusName == "STATUS_HALFTIME";
  nextPoll = millis() + (d.state == "post" ? 5 * 60000 : half ? HALFTIME_POLL_MS : POLL_MS);
  if (pending.size() >= 16) pending.pop_front();
  pending.push_back({millis(), std::move(d)});
}

// Show one update: draw it, and play whatever happened since the last one.
// `late` = it sat in the queue much longer than the delay (e.g. while
// Settings was open): show it, but don't replay old animations.
void process(TFT_eSPI& tft, const LiveData& in, uint32_t at, bool late) {
  if (kickoff::showing(eventId) && kickoff::stillWaiting(in)) return;  // e.g. a delay: the cards stay up
  LiveData d = in;
  fixTimeouts(d);
  if (lineTries > 0) lineTries = fetchOdds(d.league, d.eventId, line) ? 0 : lineTries - 1;
  d.odds = line;
  // Only compare against a recent update, so returning from Settings doesn't
  // replay old scores.
  bool consecutive = haveCur && !late && at - lastOkPoll < 60000;
  LiveData prev = cur;
  cur = d;
  syncClock(d);
  haveCur = true;
  lastOkPoll = at;

  if (!contains(welcomed, eventId)) {
    remember(welcomed, eventId);
    if (d.state == "in" && d.period == 1 && clockSecs(d.clock) >= 12 * 60) {
      // With the home team's kickoff line, e.g. "GO COOGS!"
      if (kickoff::opened(eventId)) fx::kickoff(tft, d, loreFor(d, true));  // already welcomed
      else fx::welcome(tft, d, loreFor(d, true));
      needsFull = true;
    }
  }
  if (kickoff::showing(eventId)) {  // the wait is over
    kickoff::finish();
    needsFull = true;
  }

  if (d.state == "post") {
    if (screen != Screen::Final) {
      fetchTeamStats(d, stats);
      bool homeWon = d.home.score > d.away.score;
      if (d.home.score != d.away.score && isFavTeam(homeWon ? d.home.id : d.away.id, d.league)) {
        fx::victory(tft, d, homeWon, loreFor(d, homeWon));
      }
      screen = Screen::Final;
      finalAt = millis();
      page = 0;
      pageAt = millis();
      drawCurrent(tft);
    }
    return;
  }

  if (consecutive) detectEvents(tft, prev, d);

  bool half = d.statusName == "STATUS_HALFTIME";
  if (half && screen != Screen::Halftime) {
    fx::halftimeIntro(tft, d);
    fetchTeamStats(d, stats);
    screen = Screen::Halftime;
    page = 0;
    pageAt = millis();
  } else if (!half && screen == Screen::Halftime) {
    screen = Screen::Live;
    needsFull = true;
  }
  if (screen == Screen::Live || needsFull) drawCurrent(tft);
}

void processDue(TFT_eSPI& tft) {
  uint32_t delayMs = delaySecs * 1000UL;
  while (!pending.empty() && millis() - pending.front().at >= delayMs) {
    Pending p = std::move(pending.front());
    pending.pop_front();
    process(tft, p.d, p.at, millis() - p.at > delayMs + 30000);
  }
}

void showWaiting(TFT_eSPI& tft) {
  if (kickoff::showing(eventId)) return;  // its cards stay up until there's something to show
  showLoading(tft, "Heading to the stadium",
              delaySecs ? "Syncing with your TV (" + String(delaySecs) + " s delay)"
                        : String("Loading the live game"));
}

}  // namespace

void begin(const Favs& favs, const Game& g) {
  gFavs = &favs;
  isActive = true;
  eventId = g.eventId;
  league = g.league;
  haveCur = false;
  screen = Screen::Live;
  stats.clear();
  needsFull = true;
  nextPoll = 0;
  clockKey = clockShown = "";
  clockRuns = false;
  pending.clear();
  delaySecs = loadTvDelay();
  timeoutsSeen.clear();
  espnTimeoutsLive = false;
  earlyTdPlay = "", earlyTdBase = -1;
  timeoutsLoaded = false;
  line = Odds();
  lineTries = 3;
  Serial.printf("[live] following %s (%s)\n", eventId.c_str(), league.c_str());
}

void stop() {
  isActive = false;
  clockShown = "";
  clockRuns = false;
}
bool active() { return isActive; }
bool following(const String& id) { return isActive && id == eventId; }
bool finished(const String& id) { return contains(done, id); }

void redraw(TFT_eSPI& tft) {
  delaySecs = loadTvDelay();  // may have been changed in Settings
  needsFull = true;
  if (haveCur) drawCurrent(tft);
  else if (kickoff::showing(eventId)) kickoff::redraw(tft);
  else showWaiting(tft);
}

Result tick(TFT_eSPI& tft) {
  TouchPoint p;
  if (!haveCur && kickoff::showing(eventId)) {
    if (kickoff::tick(tft, false) == kickoff::Tap::Settings) return Result::OpenSettings;
  } else if (touchTapped(p)) {
    if (GEAR_TAP.contains(p.x, p.y) || (screen == Screen::Final && page % ROUNDUP_PAGES == 0 &&
                                    p.x >= 400 && p.y < 70))
      return Result::OpenSettings;
    if (screen == Screen::Final && CLOSE.contains(p.x, p.y)) {  // leave the roundup early
      remember(done, eventId);
      isActive = false;
      return Result::Ended;
    }
    if (screen != Screen::Live) {
      page++;
      pageAt = millis();
      drawCurrent(tft);
    }
  }
  if (screen == Screen::Final && millis() - finalAt >= FINAL_HOLD_MS) {
    remember(done, eventId);
    isActive = false;
    return Result::Ended;
  }
  if ((int32_t)(millis() - nextPoll) >= 0) {
    if (!haveCur && pending.empty()) showWaiting(tft);
    poll();
  }
  processDue(tft);
  // Tick the game clock between polls.
  static uint32_t clockAt = 0;
  if (screen == Screen::Live && haveCur && clockRuns && millis() - clockAt >= 200) {
    clockAt = millis();
    String c = runningClock();
    if (c != clockShown) {
      clockShown = c;
      clockEvent = cur.eventId;
      drawLiveScreen(tft, cur, false);  // only the clock has changed
    }
  }
  if (screen == Screen::Final && page % ROUNDUP_PAGES == 0 && millis() - bulbAt >= BULB_MS) {
    bulbAt = millis();
    fx::marquee(tft, ++phase, col::bg);
  }
  // The result page stays up longer than the stats pages.
  uint32_t pageMs = screen == Screen::Final && page % ROUNDUP_PAGES == 0 ? 2 * PAGE_MS : PAGE_MS;
  if (screen != Screen::Live && millis() - pageAt > pageMs) {
    page++;
    pageAt = millis();
    drawCurrent(tft);
  }
  return Result::Continue;
}

}  // namespace live
