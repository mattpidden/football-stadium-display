#include "odds.h"

namespace odds {

String points(float v) { return String(v, v == (int)v ? 0 : 1); }

String signedPoints(float v) { return v == 0 ? String("EVEN") : (v > 0 ? "+" : "") + points(v); }

String moneyline(int v) { return v ? (v > 0 ? "+" : "") + String(v) : String("-"); }

String summary(const Odds& o) {
  String s = o.line;
  if (o.total > 0) s += (s.length() ? ", over/under " : "Over/under ") + points(o.total);
  return s;
}

String movement(const Odds& o, const String& awayAbbr, const String& homeAbbr) {
  if (!o.opened) return "";
  String s;
  if (o.line.length() && o.openSpread != o.homeSpread) {
    s = o.openSpread == 0 ? String("EVEN")
        : o.openSpread < 0 ? homeAbbr + " " + points(o.openSpread)
                           : awayAbbr + " " + points(-o.openSpread);
  }
  if (o.total > 0 && o.openTotal > 0 && o.openTotal != o.total)
    s += (s.length() ? ", over/under " : "over/under ") + points(o.openTotal);
  return s.length() ? "Opened at " + s : s;
}

Standing standing(const Odds& o, const String& awayAbbr, int away, const String& homeAbbr, int home) {
  Standing st;
  st.points = away + home;
  float margin = home - away + o.homeSpread;
  st.side = margin > 0 ? 1 : margin < 0 ? -1 : 0;
  if (st.side > 0) st.team = homeAbbr + " " + signedPoints(o.homeSpread);
  if (st.side < 0) st.team = awayAbbr + " " + signedPoints(-o.homeSpread);
  return st;
}

String verdict(const Odds& o, int away, int home) {
  if (!o.line.length() || away == home) return "";
  bool homeWon = home > away;
  float spread = homeWon ? o.homeSpread : -o.homeSpread;  // the winner's
  int ml = homeWon ? o.homeMl : o.awayMl;
  if (spread > 0) return "UPSET! They were " + (ml > 0 ? moneyline(ml) : points(spread) + "-point") + " underdogs";
  if (spread < 0 && abs(home - away) > -spread) return "Covered the " + points(-spread) + "-point spread";
  return "";
}

}  // namespace odds
