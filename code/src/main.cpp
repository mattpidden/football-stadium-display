#include <Arduino.h>
#include "watchdog.h"
#include <TFT_eSPI.h>
#include <WiFi.h>

#include "cloud.h"
#include "console.h"
#include "dashboard.h"
#include "favs.h"
#include "leds.h"
#include "night.h"
#include "busy.h"
#include "logos.h"
#include "memguard.h"
#include "ota.h"
#include "picker.h"
#include "settings.h"
#include "time_util.h"
#include "touch.h"
#include "ui.h"
#include "wifi_ui.h"

// TLS + JSON parsing need more than the default 8 KB loop() stack.
SET_LOOP_TASK_STACK_SIZE(16 * 1024);

TFT_eSPI tft;
Favs favs;

void waitForClock() {
  showLoading(tft, "Setting the game clock", "Syncing the time");
  uint32_t t0 = millis();
  while (!timeIsSet() && millis() - t0 < 10000) delay(100);
}

#ifdef SELFTEST
#include "espn.h"
void runSelfTest() {
  Serial.printf("\n=== SELFTEST heap %u, max block %u ===\n", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
  configTzTime("EST5EDT,M3.2.0,M11.1.0", "pool.ntp.org");
  uint32_t t0 = millis();
  while (!timeIsSet() && millis() - t0 < 10000) delay(100);
  Serial.printf("clock set: %d, now %ld\n", timeIsSet(), (long)time(nullptr));

  std::vector<TeamGroup> divs;
  bool ok = fetchNflDivisions(divs);
  Serial.printf("NFL divisions ok=%d n=%u\n", ok, (unsigned)divs.size());
  for (auto& d : divs) {
    String s = d.name + ":";
    for (auto& t : d.teams) s += " " + t.abbr + "(" + t.id + "," + t.name + ")";
    Serial.println(s);
  }
  for (int conf : {8, 37, 18}) {
    std::vector<TeamEntry> teams;
    ok = fetchConferenceTeams(conf, teams);
    String s = "conf " + String(conf) + " ok=" + ok + " n=" + teams.size() + ":";
    for (auto& t : teams) s += " " + t.name;
    Serial.println(s);
  }
  Fav tests[4] = {{FavKind::NflTeam, "12", "KC", "Chiefs"},
                  {FavKind::CfbTeam, "333", "ALA", "Alabama"},
                  {FavKind::Cfp, "cfp", "CFP", "CFP"},
                  {FavKind::NflPlayoffs, "nflpo", "NFL", "NFL Playoffs"}};
  for (auto& f : tests) {
    FavData d;
    ok = fetchFavData(f, d);
    const Game& g = d.game;
    Serial.printf("%s ok=%d valid=%d msg='%s' color=%04x rec=%s logo=%s\n", f.name, ok, g.valid,
                  d.message.c_str(), d.color, d.record.c_str(), d.teamLogo.c_str());
    if (g.valid) {
      Serial.printf("  %s | %s %s(%s,#%d) @ %s %s(%s,#%d) | %s | tv=%s | %s | %s | kick %s\n",
                    g.label.c_str(), g.away.abbr.c_str(), g.away.name.c_str(), g.away.score.c_str(),
                    g.away.rank, g.home.abbr.c_str(), g.home.name.c_str(), g.home.score.c_str(),
                    g.home.rank, g.state.c_str(), g.tv.c_str(), g.detail.c_str(), g.venue.c_str(),
                    formatKickoff(g.start, g.timeValid).c_str());
      Serial.printf("  countdown %s\n", formatCountdownShort(g.start - time(nullptr)).c_str());
      ensureLogo(g.away.logo, 96);
      ensureLogo(g.home.logo, 96);
    }
    if (d.teamLogo.length()) ensureLogo(d.teamLogo, 40);
    Serial.printf("  heap %u, max block %u\n", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
  }
  Serial.println("=== SELFTEST done ===");
}
#endif

void setup() {
  Serial.begin(115200);
  watchdog::begin();  // a hang restarts the board instead of freezing it
  memguard::begin();
  ota::bootCheck();  // after an update: confirm it once it's running fine
  leds::begin();  // field white, stand dark
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, TFT_BACKLIGHT_ON);

  tft.init();
  tft.setRotation(loadRotation());  // landscape, 480x320, either way up
  night::begin();    // backlight on PWM, so night mode can dim it
  busy::begin(tft);  // spinner during slow background downloads
  tft.fillScreen(col::bg);

  consoleBegin(tft);
  touchBegin(tft);
  wifiui::connectBlocking(tft);
  Serial.printf("Connected to %s, IP %s, heap %u\n", WiFi.SSID().c_str(),
                WiFi.localIP().toString().c_str(), ESP.getFreeHeap());

  logosBegin();
#ifdef SELFTEST
  runSelfTest();
#endif
  if (loadTzIndex() < 0) runTimezonePicker(tft);  // first boot
  applyTimezone();
  waitForClock();

  if (!loadFavs(favs)) runFavouritePicker(tft, favs);  // first boot
  dashboardBegin(tft, favs);
}

// Wi-Fi down for over 10 s: a "NO WI-FI" badge, drawn again every couple of
// seconds (the screen underneath redraws itself). Back online: a full redraw
// clears it, and anything that was due gets fetched straight away.
void showOffline() {
  static bool shown = false;
  static uint32_t drawnAt = 0;
  if (wifiui::offlineMs() > 10000) {
    if (!shown || millis() - drawnAt >= 2000) {
      wifiui::drawOfflineBadge(tft);
      shown = true;
      drawnAt = millis();
    }
  } else if (shown) {
    shown = false;
    dashboardRefreshAll();
    dashboardResume(tft);
  }
}

void loop() {
  watchdog::feed();
  if (dashboardLoop(tft) == DashAction::OpenSettings) {
    bool reload = runSettings(tft, favs);
    if (favs.count == 0) {
      runFavouritePicker(tft, favs);
      reload = true;
    }
    night::poke();  // stay bright a little longer
    if (reload) dashboardReload(tft, favs);  // fetches only new favourites
    else dashboardResume(tft);              // just redraw what we had
  }
  if (ota::tick(tft, dashboardQuiet())) dashboardResume(tft);  // nightly update check
  cloud::tick(tft, favs);
  logosNightly(dashboardQuiet());
  memguard::tick(dashboardQuiet());
  wifiui::keepAlive();
  showOffline();
  delay(5);
}
