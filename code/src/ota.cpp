#include "ota.h"

#include "watchdog.h"
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <StreamUtils.h>
#include <Update.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_ota_ops.h>
#include <esp_timer.h>
#include <mbedtls/sha256.h>

#include "leds.h"
#include "ota_certs.h"
#include "time_util.h"
#include "ui.h"

// The app confirms a new version itself (markGood), instead of the Arduino
// core confirming it as soon as it starts: if it crashes before then, the
// bootloader goes back to the previous version.
extern "C" bool verifyRollbackLater() { return true; }

namespace ota {
namespace {

const char* const REPO = "mattpidden/football-stadium-display";
const char* const ASSET = "firmware.bin";
const char* const AGENT = "stadium-display";  // GitHub's API wants a User-Agent
// Confirming a new version (see appReady).
bool trial = false;  // running a new version that isn't confirmed yet
bool ready = false, espnOk = false, githubOk = false;
uint32_t nextGithubTry = 0;
constexpr uint32_t GITHUB_RETRY_MS = 10 * 60000;
// And it has to have run this long, so that everything has had a go (the first
// Firestore check is 15 s in). A crash before then brings the old version back.
constexpr uint32_t PROVE_MS = 3 * 60000;
// Update timing: check GitHub as the night begins and every hour through it, so
// an update installs the night it's published, at the first quiet moment. Also
// check soon after starting, and at least once a day. If the nights aren't
// quiet (e.g. outside the US, where games are on at night), install at the
// first quiet moment once the update has waited a day.
constexpr uint32_t FIRST_CHECK_MS = 15 * 60000UL;   // after boot
constexpr uint32_t CHECK_EVERY_MS = 24 * 3600000UL;
constexpr uint32_t NIGHT_CHECK_MS = 3600000UL;
constexpr uint32_t RETRY_CHECK_MS = 3600000UL;      // GitHub unreachable
constexpr uint32_t WAIT_FOR_NIGHT_MS = 24 * 3600000UL;
constexpr uint32_t RETRY_INSTALL_MS = 6 * 3600000UL;  // after a failed install
constexpr int NIGHT_FROM = 1, NIGHT_TO = 6;           // local hours [1, 6)
uint32_t nextCheckAt = FIRST_CHECK_MS, checkedAt = 0;
bool havePending = false;
Release pending;
uint32_t pendingSince = 0, nextInstallAt = 0;

bool isNight() {
  if (!timeIsSet()) return false;
  time_t now = time(nullptr);
  struct tm lt;
  localtime_r(&now, &lt);
  return lt.tm_hour >= NIGHT_FROM && lt.tm_hour < NIGHT_TO;
}

bool pendingVerify() {
  esp_ota_img_states_t st;
  const esp_partition_t* running = esp_ota_get_running_partition();
  return running && esp_ota_get_state_partition(running, &st) == ESP_OK &&
         st == ESP_OTA_IMG_PENDING_VERIFY;
}

void secureClient(WiFiClientSecure& c) {
  c.setCACert(OTA_ROOT_CAS);  // GitHub only, certificate checked
  c.setTimeout(20);
  c.setHandshakeTimeout(15);  // seconds (the default is 120)
}

void githubHeaders(HTTPClient& http, const char* accept) {
  http.setUserAgent(AGENT);
  http.addHeader("Accept", accept);
  http.addHeader("X-GitHub-Api-Version", "2022-11-28");
}

// Progress screen.
constexpr int BAR_X = 60, BAR_Y = 244, BAR_W = SCREEN_W - 120, BAR_H = 18;
void drawProgress(TFT_eSPI& tft, size_t done, size_t total) {
  int w = total ? (int)((uint64_t)BAR_W * done / total) : 0;
  tft.fillRoundRect(BAR_X, BAR_Y, max(w, BAR_H), BAR_H, BAR_H / 2, col::accent);
  char pct[8];
  snprintf(pct, sizeof pct, "%d%%", total ? (int)(100 * (uint64_t)done / total) : 0);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(col::text, col::bg);
  tft.drawString(String("  ") + pct + "  ", SCREEN_W / 2, BAR_Y + 38, 2);
}

}  // namespace

int version() { return FW_VERSION; }

void bootCheck() {
  const esp_partition_t* p = esp_ota_get_running_partition();
  Serial.printf("[ota] version %d, running from %s\n", FW_VERSION, p ? p->label : "?");
  trial = pendingVerify();
  if (trial) Serial.println("[ota] new version on trial: confirming once ESPN and GitHub both work");
}

bool onTrial() { return trial; }

static void confirmIfProven() {
  if (!trial || !ready || !espnOk || !githubOk || millis() < PROVE_MS) return;
  if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK)
    Serial.printf("[ota] version %d confirmed\n", FW_VERSION);
  trial = false;
}

void networkOk() {
  if (!trial || espnOk) return;
  espnOk = true;
  confirmIfProven();
}

void appReady() {
  ready = true;
  confirmIfProven();
}

Release latest() {
  Release r;
  if (WiFi.status() != WL_CONNECTED) {
    r.error = "No Wi-Fi";
    return r;
  }
  WiFiClientSecure client;
  secureClient(client);
  HTTPClient http;
  http.useHTTP10(true);
  http.setTimeout(15000);
  String url = String("https://api.github.com/repos/") + REPO + "/releases/latest";
  if (!http.begin(client, url)) {
    r.error = "Couldn't reach GitHub";
    return r;
  }
  githubHeaders(http, "application/vnd.github+json");
  int code = http.GET();
  if (code != HTTP_CODE_OK) {
    http.end();
    if (code == 404) r.error = "No releases yet";
    else if (code == 403 || code == 429) r.error = "GitHub is busy, try again later";
    else r.error = code < 0 ? String("Connection failed (") + code + ")" : "GitHub said HTTP " + String(code);
    Serial.printf("[ota] check: %s\n", r.error.c_str());
    return r;
  }

  JsonDocument filter;
  filter["tag_name"] = true;
  filter["body"] = true;
  JsonObject fa = filter["assets"][0].to<JsonObject>();
  for (const char* k : {"name", "url", "size", "digest"}) fa[k] = true;
  JsonDocument doc;
  ReadBufferingStream stream(http.getStream(), 512);
  DeserializationError err = deserializeJson(doc, stream, DeserializationOption::Filter(filter));
  http.end();
  if (err) {
    r.error = String("Bad reply from GitHub (") + err.c_str() + ")";
    return r;
  }

  r.tag = doc["tag_name"] | "";
  String t = r.tag;
  if (t.startsWith("v") || t.startsWith("V")) t.remove(0, 1);
  r.version = t.toInt();
  r.notes = doc["body"] | "";
  if (r.notes.length() > 300) r.notes = r.notes.substring(0, 297) + "...";
  for (JsonVariantConst a : doc["assets"].as<JsonArrayConst>()) {
    if (strcmp(a["name"] | "", ASSET) != 0) continue;
    r.assetUrl = a["url"] | "";
    r.size = a["size"] | 0;
    String dig = a["digest"] | "";
    if (dig.startsWith("sha256:")) r.sha256 = dig.substring(7);
  }
  githubOk = true;  // GitHub answered with a release: updates still work
  if (r.version <= 0) r.error = "Release tag \"" + r.tag + "\" isn't v<number>";
  else if (r.assetUrl.isEmpty()) r.error = r.tag + " has no " + ASSET;
  else r.ok = true;
  Serial.printf("[ota] latest release %s (version %d), running %d%s%s\n", r.tag.c_str(), r.version,
                FW_VERSION, r.ok ? "" : ": ", r.error.c_str());
  return r;
}

bool install(TFT_eSPI& tft, const Release& r, String& error) {
  if (!r.ok) {
    error = r.error;
    return false;
  }
  leds::off();
  showLoading(tft, "Installing update", "Version " + String(r.version) + "  -  please don't unplug");
  tft.drawRoundRect(BAR_X - 2, BAR_Y - 2, BAR_W + 4, BAR_H + 4, BAR_H / 2 + 2, col::muted);
  drawProgress(tft, 0, 1);

  // 1. GitHub's asset API answers with a redirect to a short-lived download
  //    link on release-assets.githubusercontent.com.
  String location;
  {
    WiFiClientSecure client;
    secureClient(client);
    HTTPClient http;
    http.setTimeout(15000);
    if (!http.begin(client, r.assetUrl)) {
      error = "Couldn't reach GitHub";
      return false;
    }
    githubHeaders(http, "application/octet-stream");
    const char* keep[] = {"Location"};
    http.collectHeaders(keep, 1);
    int code = http.GET();
    location = http.header("Location");
    http.end();
    if (code != 302 && code != 301 && code != 307) {
      error = "Download link: HTTP " + String(code);
      return false;
    }
  }

  // 2. Download straight into the spare app slot.
  WiFiClientSecure client;
  secureClient(client);
  HTTPClient http;
  http.useHTTP10(true);
  http.setTimeout(20000);
  if (location.isEmpty() || !http.begin(client, location)) {
    error = "No download link";
    return false;
  }
  http.setUserAgent(AGENT);
  int code = http.GET();
  if (code != HTTP_CODE_OK) {
    http.end();
    error = "Download: HTTP " + String(code);
    return false;
  }
  int len = http.getSize();
  size_t total = len > 0 ? (size_t)len : r.size;
  if (!Update.begin(total ? total : UPDATE_SIZE_UNKNOWN)) {
    http.end();
    error = String("Can't start: ") + Update.errorString();
    return false;
  }

  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts_ret(&sha, 0);
  static uint8_t buf[4096];
  WiFiClient* s = http.getStreamPtr();
  size_t got = 0;
  uint32_t lastData = millis(), lastDraw = 0;
  bool failed = false;
  while (total == 0 || got < total) {
    watchdog::feed();  // a download takes a minute or two
    int avail = s->available();
    if (avail <= 0) {
      if (!s->connected() && avail <= 0) break;
      if (millis() - lastData > 20000) {
        error = "Download stalled";
        failed = true;
        break;
      }
      delay(2);
      continue;
    }
    int n = s->read(buf, min((size_t)avail, sizeof buf));
    if (n <= 0) continue;
    lastData = millis();
    mbedtls_sha256_update_ret(&sha, buf, n);
    if (Update.write(buf, n) != (size_t)n) {
      error = String("Write failed: ") + Update.errorString();
      failed = true;
      break;
    }
    got += n;
    if (millis() - lastDraw > 250) {
      lastDraw = millis();
      drawProgress(tft, got, total);
    }
  }
  http.end();
  uint8_t digest[32];
  mbedtls_sha256_finish_ret(&sha, digest);
  mbedtls_sha256_free(&sha);

  if (!failed && total && got != total) {
    error = "Download cut short (" + String((unsigned)got) + " of " + String((unsigned)total) + " bytes)";
    failed = true;
  }
  if (!failed && r.sha256.length()) {
    char hex[65];
    for (int i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", digest[i]);
    if (!r.sha256.equalsIgnoreCase(hex)) {
      error = "Checksum didn't match";
      failed = true;
    }
  }
  if (failed) {
    Update.abort();
    Serial.printf("[ota] install failed: %s\n", error.c_str());
    return false;
  }
  // end() also checks the image itself and points the bootloader at it.
  if (!Update.end(true)) {
    error = String("Not installed: ") + Update.errorString();
    Serial.printf("[ota] install failed: %s\n", error.c_str());
    return false;
  }
  drawProgress(tft, total, total);
  Serial.printf("[ota] installed version %d (%u bytes), restarting\n", r.version, (unsigned)got);
  drawCentered(tft, "Installed! Restarting...", 300, 4, col::accent, col::bg);
  delay(1500);
  ESP.restart();
  return true;  // not reached
}

bool tick(TFT_eSPI& tft, bool quiet) {
  if (WiFi.status() != WL_CONNECTED) return false;
  uint32_t ms = millis();
  confirmIfProven();
  if (trial && ready && !githubOk && (int32_t)(ms - nextGithubTry) >= 0) {
    nextGithubTry = ms + GITHUB_RETRY_MS;  // until GitHub answers
    latest();
    confirmIfProven();
  }
  // Not straight after starting, even at night: if a new version had to be
  // undone, that leaves a while before it's tried again.
  const bool night = isNight();
  if ((int32_t)(ms - nextCheckAt) >= 0 ||
      (night && quiet && ms >= FIRST_CHECK_MS && ms - checkedAt >= NIGHT_CHECK_MS)) {
    checkedAt = ms;
    Release r = latest();
    nextCheckAt = ms + (r.ok ? CHECK_EVERY_MS : RETRY_CHECK_MS);
    if (r.newer() && (!havePending || r.version != pending.version)) {
      pending = r;
      havePending = true;
      pendingSince = nextInstallAt = ms;
      Serial.printf("[ota] version %d available, installing at a quiet time\n", r.version);
    }
  }
  if (!havePending || !quiet || !timeIsSet() || (int32_t)(ms - nextInstallAt) < 0) return false;
  if (!night && ms - pendingSince < WAIT_FOR_NIGHT_MS) return false;
  String error;
  install(tft, pending, error);  // restarts if it worked
  // It didn't: stay on this version and try again later.
  Serial.printf("[ota] install failed: %s\n", error.c_str());
  nextInstallAt = millis() + RETRY_INSTALL_MS;
  return true;
}

}  // namespace ota
