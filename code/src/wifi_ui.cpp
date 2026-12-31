#include "wifi_ui.h"

#include "watchdog.h"
#include <Preferences.h>
#include <WiFi.h>

#include <algorithm>
#include <vector>

#include "touch.h"
#include "ui.h"

namespace {

// ---------------------------------------------------------------- storage --
// Credentials live in the ESP32's NVS flash partition, so they survive power
// cycles and re-flashing (unless you erase flash).

void saveCreds(const String& ssid, const String& pass) {
  Preferences prefs;
  prefs.begin("wifi", false);
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  prefs.end();
}

bool loadCreds(String& ssid, String& pass) {
  Preferences prefs;
  if (!prefs.begin("wifi", true)) return false;
  ssid = prefs.getString("ssid", "");
  pass = prefs.getString("pass", "");
  prefs.end();
  return ssid.length() > 0;
}

// ---------------------------------------------------------------- connect --
enum class ConnResult { Ok, NoSsid, Failed, Cancelled };

ConnResult connectWithProgress(TFT_eSPI& tft, const String& ssid,
                               const String& pass, uint32_t timeoutMs,
                               const String& note = "") {
  showLoading(tft, "Joining the huddle", "Connecting to " + ssid + note);
  Rect cancel{SCREEN_W / 2 - 70, 240, 140, 44};
  drawButton(tft, cancel, "Cancel", col::panelHi);

  WiFi.disconnect();
  delay(100);
  WiFi.begin(ssid.c_str(), pass.length() ? pass.c_str() : nullptr);

  uint32_t start = millis();
  uint32_t lastAnim = 0;
  int frame = 0;
  while (millis() - start < timeoutMs) {
    watchdog::feed();
    wl_status_t st = WiFi.status();
    if (st == WL_CONNECTED) return ConnResult::Ok;
    if (st == WL_CONNECT_FAILED) {
      WiFi.disconnect();
      return ConnResult::Failed;
    }
    if (st == WL_NO_SSID_AVAIL && millis() - start > 6000) {
      WiFi.disconnect();
      return ConnResult::NoSsid;
    }

    if (millis() - lastAnim > 250) {  // three bouncing dots
      lastAnim = millis();
      for (int i = 0; i < 3; i++) {
        tft.fillCircle(SCREEN_W / 2 - 24 + i * 24, 220, 6,
                       i == frame % 3 ? col::accent : col::panelHi);
      }
      frame++;
    }

    TouchPoint p;
    if (touchTapped(p) && cancel.contains(p.x, p.y)) {
      WiFi.disconnect();
      return ConnResult::Cancelled;
    }
    delay(20);
  }
  WiFi.disconnect();
  return ConnResult::Failed;
}

// ------------------------------------------------------------------- scan --
struct Net {
  String ssid;
  int32_t rssi;
  bool secure;
};

std::vector<Net> scan(TFT_eSPI& tft) {
  showLoading(tft, "Scanning the airwaves", "Looking for Wi-Fi networks");

  // Scanning works while connected; only stop a pending connection attempt.
  if (!WiFi.isConnected()) {
    WiFi.disconnect();
    delay(100);
  }
  int n = WiFi.scanNetworks();

  std::vector<Net> nets;
  for (int i = 0; i < n; i++) {
    String ssid = WiFi.SSID(i);
    if (ssid.isEmpty()) continue;  // hidden network
    int32_t rssi = WiFi.RSSI(i);
    auto it = std::find_if(nets.begin(), nets.end(),
                           [&](const Net& x) { return x.ssid == ssid; });
    if (it != nets.end()) {  // same SSID from several access points
      it->rssi = std::max(it->rssi, rssi);
    } else {
      nets.push_back({ssid, rssi, WiFi.encryptionType(i) != WIFI_AUTH_OPEN});
    }
  }
  WiFi.scanDelete();
  std::sort(nets.begin(), nets.end(),
            [](const Net& a, const Net& b) { return a.rssi > b.rssi; });
  return nets;
}

// ----------------------------------------------------------- network list --
constexpr int LIST_Y0 = 50;
constexpr int ROW_H = 48;
constexpr int ROWS_PER_PAGE = 5;
const Rect btnRescan{SCREEN_W - 106, 6, 98, 32};
const Rect btnPrev{8, SCREEN_H - 30, 96, 26};
const Rect btnNext{SCREEN_W - 104, SCREEN_H - 30, 96, 26};

Rect rowRect(int i) { return {8, (int16_t)(LIST_Y0 + i * ROW_H), SCREEN_W - 16, ROW_H - 4}; }

void drawSignal(TFT_eSPI& tft, int x, int baseY, int32_t rssi, uint16_t bg) {
  int level = rssi >= -55 ? 4 : rssi >= -65 ? 3 : rssi >= -75 ? 2 : 1;
  for (int b = 0; b < 4; b++) {
    int h = 6 + b * 5;
    tft.fillRect(x + b * 7, baseY - h, 5, h, b < level ? col::text : col::panelHi);
  }
  (void)bg;
}

void drawLock(TFT_eSPI& tft, int x, int cy, uint16_t bg) {
  tft.drawRoundRect(x + 2, cy - 8, 9, 11, 4, col::muted);
  tft.drawRoundRect(x + 3, cy - 7, 7, 9, 3, col::muted);
  tft.fillRoundRect(x, cy - 2, 13, 10, 2, col::muted);
  (void)bg;
}

void drawList(TFT_eSPI& tft, const std::vector<Net>& nets, int page, bool allowBack) {
  tft.fillScreen(col::bg);
  drawHeader(tft, allowBack ? "Wi-Fi" : "Choose a Wi-Fi network", allowBack ? "Back" : nullptr);
  drawButton(tft, btnRescan, "Rescan", col::panelHi);

  if (nets.empty()) {
    drawCentered(tft, "No networks found", 150, 4, col::muted, col::bg);
    drawCentered(tft, "Tap Rescan to try again", 185, 2, col::muted, col::bg);
    return;
  }

  int pages = (nets.size() + ROWS_PER_PAGE - 1) / ROWS_PER_PAGE;
  for (int i = 0; i < ROWS_PER_PAGE; i++) {
    size_t idx = page * ROWS_PER_PAGE + i;
    if (idx >= nets.size()) break;
    const Net& n = nets[idx];
    Rect r = rowRect(i);
    tft.fillRoundRect(r.x, r.y, r.w, r.h, 6, col::panel);
    tft.setTextDatum(ML_DATUM);
    bool current = WiFi.isConnected() && n.ssid == WiFi.SSID();
    tft.setTextColor(current ? col::accent : col::text, col::panel);
    tft.drawString(fitText(tft, n.ssid, r.w - (current ? 190 : 90), 4), r.x + 12, r.y + r.h / 2 + 1, 4);
    if (current) {
      tft.setTextDatum(MR_DATUM);
      tft.setTextColor(col::accent, col::panel);
      tft.drawString("Connected", r.x + r.w - 76, r.y + r.h / 2, 2);
    }
    int cy = r.y + r.h / 2;
    if (n.secure) drawLock(tft, r.x + r.w - 66, cy, col::panel);
    drawSignal(tft, r.x + r.w - 40, cy + 11, n.rssi, col::panel);
  }

  if (pages > 1) {
    char buf[16];
    snprintf(buf, sizeof(buf), "%d / %d", page + 1, pages);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(col::muted, col::bg);
    tft.drawString(buf, SCREEN_W / 2, btnPrev.y + btnPrev.h / 2, 2);
    if (page > 0) drawButton(tft, btnPrev, "< Prev", col::panelHi);
    if (page < pages - 1) drawButton(tft, btnNext, "Next >", col::panelHi);
  }
}

// --------------------------------------------------------------- keyboard --
// Layers: 0 lower, 1 upper, 2 symbols, 3 more symbols.
// Between the two symbol pages every printable ASCII character is reachable.
const char* const LAYERS[4][3] = {
    {"qwertyuiop", "asdfghjkl", "zxcvbnm"},
    {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"},
    {"1234567890", "-/:;()$&@\"", ".,?!'_`"},
    {"[]{}#%^*+=", "\\|~<>", ".,?!'_`"},
};

constexpr int KB_Y0 = 110;
constexpr int KEY_PITCH_Y = 52;
constexpr int KEY_H = 48;
constexpr int KEY_PITCH_X = 48;
constexpr int KEY_W = 44;
constexpr size_t MAX_PASS = 63;  // WPA2 limit

// What the keyboard is asking for.
struct Prompt {
  String title;
  const char* placeholder;
  const char* done;  // the green button
  size_t maxLen;
  bool password;  // hidden until you tap Show
};

const Rect btnCancel{6, 6, 84, 32};
Rect field{8, 52, SCREEN_W - 100, 48};  // full width without a Show button
const Rect btnShow{SCREEN_W - 86, 52, 78, 48};
const Rect btnShift{2, KB_Y0 + 2 * KEY_PITCH_Y, 66, KEY_H};
const Rect btnDel{SCREEN_W - 68, KB_Y0 + 2 * KEY_PITCH_Y, 66, KEY_H};
const Rect btnMode{2, KB_Y0 + 3 * KEY_PITCH_Y, 86, KEY_H};
const Rect btnSpace{92, KB_Y0 + 3 * KEY_PITCH_Y, 250, KEY_H};
const Rect btnConnect{346, KB_Y0 + 3 * KEY_PITCH_Y, 132, KEY_H};

Rect keyRect(int row, int i, int count) {
  int x0 = (SCREEN_W - count * KEY_PITCH_X) / 2 + 2;
  return {(int16_t)(x0 + i * KEY_PITCH_X), (int16_t)(KB_Y0 + row * KEY_PITCH_Y),
          KEY_W, KEY_H};
}

void drawKey(TFT_eSPI& tft, const Rect& r, char c, uint16_t fill) {
  char s[2] = {c, 0};
  drawButton(tft, r, s, fill, col::text, 4);
}

void drawKeyboard(TFT_eSPI& tft, int layer, const Prompt& ask) {
  tft.fillRect(0, KB_Y0, SCREEN_W, SCREEN_H - KB_Y0, col::bg);
  for (int row = 0; row < 3; row++) {
    const char* keys = LAYERS[layer][row];
    int n = strlen(keys);
    for (int i = 0; i < n; i++) drawKey(tft, keyRect(row, i, n), keys[i], col::key);
  }
  const char* shiftLabel = layer == 0 ? "shift" : layer == 1 ? "SHIFT" : layer == 2 ? "#+=" : "123";
  drawButton(tft, btnShift, shiftLabel, layer == 1 ? col::panelHi : col::keySpecial);
  drawButton(tft, btnDel, "del", col::keySpecial);
  drawButton(tft, btnMode, layer < 2 ? "123" : "ABC", col::keySpecial);
  drawButton(tft, btnSpace, "space", col::key);
  drawButton(tft, btnConnect, ask.done, col::accent);
}

void drawField(TFT_eSPI& tft, const String& pass, bool show, const Prompt& ask) {
  tft.fillRoundRect(field.x, field.y, field.w, field.h, 6, col::panel);
  tft.setTextDatum(ML_DATUM);
  int maxW = field.w - 28;
  if (pass.isEmpty()) {
    tft.setTextColor(col::muted, col::panel);
    tft.drawString(ask.placeholder, field.x + 12, field.y + field.h / 2 + 1, 4);
    tft.fillRect(field.x + 10, field.y + 10, 2, field.h - 20, col::accent);
    return;
  }
  String shown = show ? pass : String();
  if (!show) for (size_t i = 0; i < pass.length(); i++) shown += '*';
  // If it's too long, show the end (where you're typing).
  while (shown.length() > 1 && tft.textWidth(shown, 4) > maxW) shown.remove(0, 1);
  tft.setTextColor(col::text, col::panel);
  tft.drawString(shown, field.x + 12, field.y + field.h / 2 + 1, 4);
  int cx = field.x + 13 + tft.textWidth(shown, 4);
  tft.fillRect(cx, field.y + 10, 2, field.h - 20, col::accent);
}

// Flash a key briefly so taps feel responsive.
void flash(TFT_eSPI& tft, const Rect& r, const char* label, uint16_t normal) {
  drawButton(tft, r, label, col::keyPressed, col::text, strlen(label) == 1 ? 4 : 2);
  delay(70);
  drawButton(tft, r, label, normal, col::text, strlen(label) == 1 ? 4 : 2);
}

// Returns false if the user cancelled.
bool promptText(TFT_eSPI& tft, const Prompt& ask, String& pass) {
  int layer = ask.password || pass.length() ? 0 : 1;  // a name starts with a capital
  bool show = !ask.password;
  field.w = ask.password ? SCREEN_W - 100 : SCREEN_W - 16;

  tft.fillScreen(col::bg);
  drawButton(tft, btnCancel, "Cancel", col::panelHi);
  tft.setTextDatum(ML_DATUM);
  tft.setTextColor(col::text, col::bg);
  tft.drawString(fitText(tft, ask.title, SCREEN_W - 120, 4), 104, 23, 4);
  if (ask.password) drawButton(tft, btnShow, "Show", col::panelHi);
  drawField(tft, pass, show, ask);
  drawKeyboard(tft, layer, ask);

  TouchPoint p;
  for (;;) {
    if (!touchTapped(p)) {
      delay(5);
      continue;
    }
    if (btnCancel.contains(p.x, p.y)) return false;
    if (btnConnect.contains(p.x, p.y)) return true;

    if (ask.password && btnShow.contains(p.x, p.y)) {
      show = !show;
      drawButton(tft, btnShow, show ? "Hide" : "Show", col::panelHi);
      drawField(tft, pass, show, ask);
      continue;
    }
    if (btnDel.contains(p.x, p.y)) {
      flash(tft, btnDel, "del", col::keySpecial);
      if (pass.length()) pass.remove(pass.length() - 1);
      if (pass.isEmpty() && !ask.password && layer == 0) {
        layer = 1;
        drawKeyboard(tft, layer, ask);
      }
      drawField(tft, pass, show, ask);
      continue;
    }
    if (btnShift.contains(p.x, p.y)) {
      layer = layer == 0 ? 1 : layer == 1 ? 0 : layer == 2 ? 3 : 2;
      drawKeyboard(tft, layer, ask);
      continue;
    }
    if (btnMode.contains(p.x, p.y)) {
      layer = layer < 2 ? 2 : 0;
      drawKeyboard(tft, layer, ask);
      continue;
    }
    if (btnSpace.contains(p.x, p.y)) {
      flash(tft, btnSpace, "space", col::key);
      if (pass.length() < ask.maxLen) pass += ' ';
      drawField(tft, pass, show, ask);
      continue;
    }

    for (int row = 0; row < 3; row++) {
      const char* keys = LAYERS[layer][row];
      int n = strlen(keys);
      for (int i = 0; i < n; i++) {
        Rect r = keyRect(row, i, n);
        if (!r.contains(p.x, p.y)) continue;
        if (pass.length() < ask.maxLen) pass += keys[i];
        drawField(tft, pass, show, ask);
        if (layer == 1) {  // shift is one-shot, like a phone keyboard
          layer = 0;
          drawKeyboard(tft, layer, ask);
        } else {
          char s[2] = {keys[i], 0};
          flash(tft, r, s, col::key);
        }
        goto next;
      }
    }
  next:;
  }
}

}  // namespace

// ----------------------------------------------------------------- public --
namespace wifiui {

bool editText(TFT_eSPI& tft, const String& title, const char* placeholder, size_t maxLen, String& text) {
  return promptText(tft, {title, placeholder, "Save", maxLen, false}, text);
}

void forget() {
  Preferences prefs;
  prefs.begin("wifi", false);
  prefs.clear();
  prefs.end();
}

bool runPicker(TFT_eSPI& tft, bool allowBack) {
  std::vector<Net> nets = scan(tft);
  int page = 0;
  drawList(tft, nets, page, allowBack);

  TouchPoint p;
  for (;;) {
    if (!touchTapped(p)) {
      delay(10);
      continue;
    }
    int pages = (nets.size() + ROWS_PER_PAGE - 1) / ROWS_PER_PAGE;

    if (allowBack && BACK_TAP.contains(p.x, p.y)) {
      // A failed attempt may have dropped us; get back on the saved network.
      String ssid, pass;
      if (!WiFi.isConnected() && loadCreds(ssid, pass)) {
        connectWithProgress(tft, ssid, pass, 15000);
      }
      return false;
    }
    if (btnRescan.contains(p.x, p.y)) {
      nets = scan(tft);
      page = 0;
      drawList(tft, nets, page, allowBack);
      continue;
    }
    if (pages > 1 && page > 0 && btnPrev.contains(p.x, p.y)) {
      drawList(tft, nets, --page, allowBack);
      continue;
    }
    if (pages > 1 && page < pages - 1 && btnNext.contains(p.x, p.y)) {
      drawList(tft, nets, ++page, allowBack);
      continue;
    }

    for (int i = 0; i < ROWS_PER_PAGE; i++) {
      size_t idx = page * ROWS_PER_PAGE + i;
      if (idx >= nets.size() || !rowRect(i).contains(p.x, p.y)) continue;
      Net net = nets[idx];
      if (WiFi.isConnected() && net.ssid == WiFi.SSID()) return true;  // already on it

      String pass;
      if (net.secure && !promptText(tft, {net.ssid, "Password", "Connect", MAX_PASS, true}, pass)) {
        drawList(tft, nets, page, allowBack);
        break;
      }
      ConnResult r = connectWithProgress(tft, net.ssid, pass, 20000);
      if (r == ConnResult::Ok) {
        saveCreds(net.ssid, pass);
        return true;
      }
      if (r == ConnResult::NoSsid) {
        showMessage(tft, "Network not found", "It may be out of range. Try rescanning.", col::danger);
      } else if (r == ConnResult::Failed) {
        showMessage(tft, "Couldn't connect", "Check the password and try again.", col::danger);
      }
      drawList(tft, nets, page, allowBack);
      break;
    }
  }
}

namespace {
// A few goes at the saved network. The first attempt after power-up can fail
// even with the right password (router still booting after a power cut, a
// slow handshake), so one failure doesn't mean the password is wrong.
ConnResult trySaved(TFT_eSPI& tft, const String& ssid, const String& pass) {
  constexpr int TRIES = 3;
  ConnResult r = ConnResult::Failed;
  for (int i = 0; i < TRIES; i++) {
    String note = i ? "  (try " + String(i + 1) + " of " + String(TRIES) + ")" : "";
    r = connectWithProgress(tft, ssid, pass, i ? 20000 : 15000, note);
    Serial.printf("[wifi] %s attempt %d: %s\n", ssid.c_str(), i + 1,
                  r == ConnResult::Ok ? "ok" : r == ConnResult::NoSsid ? "not found"
                                      : r == ConnResult::Cancelled ? "cancelled" : "failed");
    if (r == ConnResult::Ok || r == ConnResult::Cancelled) return r;
    delay(1000);
  }
  return r;
}

// The saved network didn't connect. Keeps the password, says so, and keeps
// retrying by itself; choosing a different network is a separate button.
void savedNetworkDown(TFT_eSPI& tft, const String& ssid, const String& pass, ConnResult last) {
  constexpr uint32_t RETRY_MS = 30000;
  const Rect bRetry{40, 232, 190, 50}, bChoose{250, 232, 190, 50};
  for (;;) {
    tft.fillScreen(col::bg);
    drawHeader(tft, "Wi-Fi");
    drawCentered(tft, "Can't reach " + fitText(tft, ssid, SCREEN_W - 200, 4), 78, 4, col::text, col::bg);
    String why = last == ConnResult::NoSsid
                     ? "The network isn't showing up. If the router was just switched on, give it a minute."
                     : last == ConnResult::Cancelled
                           ? "Connecting was cancelled."
                           : "The network is there but didn't let the display join. This often fixes itself.";
    drawWrapped(tft, why, SCREEN_W / 2, 112, SCREEN_W - 60, 2, 18, 3, col::muted, col::bg);
    drawCentered(tft, "Your Wi-Fi password is still saved.", 176, 2, col::accent, col::bg);
    drawButton(tft, bRetry, "Try again", col::accent, col::text, 4);
    drawButton(tft, bChoose, "Other network", col::panelHi, col::text, 4);

    uint32_t start = millis();
    int shown = -1;
    bool retry = false;
    for (;;) {
      int left = (int)((RETRY_MS - (millis() - start)) / 1000);
      if (left < 0) { retry = true; break; }
      if (left != shown) {
        shown = left;
        tft.fillRect(0, 196, SCREEN_W, 22, col::bg);
        drawCentered(tft, "Trying again in " + String(left + 1) + " s", 206, 2, col::muted, col::bg);
      }
      TouchPoint p;
      if (touchTapped(p)) {
        if (bRetry.contains(p.x, p.y)) { retry = true; break; }
        if (bChoose.contains(p.x, p.y)) {
          if (runPicker(tft, true) && WiFi.isConnected()) return;  // joined another network
          if (WiFi.isConnected()) return;  // Back reconnected to the saved one
          break;                           // redraw this screen
        }
      }
      delay(20);
    }
    if (!retry) continue;
    last = trySaved(tft, ssid, pass);
    if (last == ConnResult::Ok) return;
  }
}
}  // namespace

namespace {
uint32_t downSince = 0;  // millis() when Wi-Fi dropped, 0 = connected
}

uint32_t offlineMs() { return downSince ? millis() - downSince : 0; }

void drawOfflineBadge(TFT_eSPI& tft) {
  const int x = 6, y = 292, w = 106, h = 24;
  tft.fillRoundRect(x, y, w, h, h / 2, col::danger);
  // Wi-Fi fan with a slash through it.
  int cx = x + 17, cy = y + 18;
  tft.drawArc(cx, cy, 12, 10, 135, 225, TFT_WHITE, col::danger, false);
  tft.drawArc(cx, cy, 7, 5, 135, 225, TFT_WHITE, col::danger, false);
  tft.fillCircle(cx, cy - 1, 2, TFT_WHITE);
  tft.drawLine(cx - 9, cy - 13, cx + 7, cy + 1, TFT_WHITE);
  tft.drawLine(cx - 8, cy - 14, cx + 8, cy, col::danger);
  tft.setTextDatum(ML_DATUM);
  tft.setTextColor(TFT_WHITE, col::danger);
  tft.drawString("NO WI-FI", x + 34, y + h / 2 + 1, 2);
}

void keepAlive() {
  static uint32_t lastTry = 0;
  if (WiFi.status() == WL_CONNECTED) {
    if (downSince) Serial.printf("[wifi] back after %lu s\n", (millis() - downSince) / 1000);
    downSince = 0;
    return;
  }
  if (!downSince) {
    downSince = millis() | 1;
    Serial.println("[wifi] connection lost");
  }
  // Give auto-reconnect 30 s, then nudge it every 30 s (doesn't block).
  if (millis() - downSince >= 30000 && millis() - lastTry >= 30000) {
    lastTry = millis();
    Serial.println("[wifi] reconnecting");
    WiFi.reconnect();
  }
}

void connectBlocking(TFT_eSPI& tft) {
  WiFi.persistent(false);  // we store credentials ourselves (Preferences)
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);

  String ssid, pass;
  if (!loadCreds(ssid, pass)) {
    runPicker(tft);  // first setup: nothing saved yet
    return;
  }
  ConnResult r = trySaved(tft, ssid, pass);
  if (r != ConnResult::Ok) savedNetworkDown(tft, ssid, pass, r);
}

}  // namespace wifiui
