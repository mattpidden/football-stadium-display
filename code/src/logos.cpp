#include "logos.h"

#include <LittleFS.h>
#include <PNGdec.h>

#include <sys/stat.h>
#include <utime.h>

#include <algorithm>
#include <new>
#include <vector>

#include "net.h"
#include "time_util.h"
#include "ui.h"

namespace {
bool fsOk = false;
// Logos that just failed to download, so the live view (which checks every
// 10 s) doesn't freeze on the same failing download over and over.
struct Failed {
  String key;
  uint32_t at;
};
std::vector<Failed> failed;
constexpr uint32_t RETRY_FAILED_MS = 30 * 60000;

bool recentlyFailed(const String& key) {
  for (size_t i = 0; i < failed.size(); i++) {
    if (failed[i].key != key) continue;
    if (millis() - failed[i].at < RETRY_FAILED_MS) return true;
    failed.erase(failed.begin() + i);
    return false;
  }
  return false;
}
const char* const DIR = "/logo";
constexpr int MAX_SIZE = 128;
// Card / background colour in PNGdec's 0x00BBGGRR order, for alpha blending.
constexpr uint32_t BLEND_CARD = ((uint32_t)col::cardB << 16) | ((uint32_t)col::cardG << 8) | col::cardR;
constexpr uint32_t BLEND_BG = (28u << 16) | (18u << 8) | 12u;  // col::bg = rgb(12, 18, 28)

// LittleFS.exists() logs an error for every missing file; stat() is quiet.
bool cached(const String& path) {
  struct stat st;
  return stat((String("/littlefs") + path).c_str(), &st) == 0;
}

// A file's date says when its picture was last used, to within TOUCH_SECS (so
// that using one seldom means writing to flash).
constexpr long TOUCH_SECS = 6 * 3600;

// Like cached(), for a picture that's about to be used.
bool cachedForUse(const String& path) {
  String full = "/littlefs" + path;
  struct stat st;
  if (stat(full.c_str(), &st) != 0) return false;
  time_t now = time(nullptr);
  if (timeIsSet() && labs((long)(now - st.st_mtime)) > TOUCH_SECS) {
    struct utimbuf t;
    t.actime = t.modtime = now;
    utime(full.c_str(), &t);
  }
  return true;
}

void noteFailure(const String& path) {
  if (failed.size() >= 32) failed.erase(failed.begin());  // the oldest
  failed.push_back({path, millis()});
}

constexpr size_t MIN_FREE = 64 * 1024;       // always kept free
constexpr size_t MAKE_FREE = 100 * 1024;     // when it runs low, clear this much
constexpr size_t NIGHTLY_FREE = 200 * 1024;  // a game's logos and player photos fit
constexpr long NIGHTLY_KEEP_SECS = 2 * 86400L;  // overnight, never touch what's in use
constexpr long STALE_SECS = 30 * 86400L;        // nobody has looked at it for a month
constexpr int NIGHT_FROM = 1, NIGHT_TO = 6;     // local hours
int tidiedOn = -1;                              // day of the year

size_t freeBytes() {
  size_t total = LittleFS.totalBytes(), used = LittleFS.usedBytes();
  return total > used ? total - used : 0;
}

// Deletes the pictures that haven't been used for longest until `want` bytes
// are free. Overnight it spares those used lately, and also deletes stale ones
// and halves of downloads cut off by a power cut.
void tidy(size_t want, bool nightly) {
  struct Pic {
    String path;
    time_t used;
    size_t size;
  };
  std::vector<Pic> pics;
  fs::File dir = LittleFS.open(DIR);
  for (fs::File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    Pic p;
    p.path = String(DIR) + "/" + f.name();
    struct stat st;
    if (stat(("/littlefs" + p.path).c_str(), &st) != 0) continue;
    p.used = p.path.endsWith(".tmp") ? 0 : st.st_mtime;
    p.size = ((size_t)st.st_size + 4095) / 4096 * 4096;  // files fill whole blocks
    pics.push_back(p);
  }
  dir.close();
  std::sort(pics.begin(), pics.end(), [](const Pic& a, const Pic& b) { return a.used < b.used; });

  const time_t now = time(nullptr);
  size_t space = freeBytes();
  int gone = 0;
  for (const Pic& p : pics) {
    const bool leftover = nightly && (p.used == 0 || now - p.used > STALE_SECS);
    if (!leftover && (space >= want || (nightly && now - p.used < NIGHTLY_KEEP_SECS))) break;
    if (!LittleFS.remove(p.path)) continue;
    space += p.size;
    gone++;
  }
  Serial.printf("[logos] %s: removed %d of %u pictures, %u KB free\n", nightly ? "nightly tidy" : "making room",
                gone, (unsigned)pics.size(), (unsigned)(freeBytes() / 1024));
}

String cachePath(const String& href, int size, bool onBg) {
  uint32_t h = 5381;
  for (size_t i = 0; i < href.length(); i++) h = (h * 33) ^ (uint8_t)href[i];
  char buf[40];
  snprintf(buf, sizeof(buf), "%s/%08lx_%d%s.bin", DIR, (unsigned long)h, size, onBg ? "b" : "");
  return buf;
}

// https://a.espncdn.com/i/teamlogos/nfl/500/kc.png
//   -> https://a.espncdn.com/combiner/i?img=/i/teamlogos/nfl/500-dark/kc.png&w=96&h=96
String resizerUrl(const String& href, int size, bool dark) {
  int p = href.indexOf("/i/");
  if (p < 0) return "";
  String path = href.substring(p);
  if (dark) path.replace("/500/", "/500-dark/");  // variant made for dark backgrounds
  String url = "https://a.espncdn.com/combiner/i?img=" + path + "&w=" + size + "&h=" + size;
  if (path.startsWith("/i/headshots/")) url += "&scale=crop";  // player photos aren't square
  return url;
}

struct DecodeCtx {
  PNG* png;
  fs::File* file;
  uint32_t blend;
  uint16_t line[MAX_SIZE];
};

int onPngLine(PNGDRAW* d) {
  auto* ctx = (DecodeCtx*)d->pUser;
  ctx->png->getLineAsRGB565(d, ctx->line, PNG_RGB565_BIG_ENDIAN, ctx->blend);
  ctx->file->write((uint8_t*)ctx->line, d->iWidth * 2);
  return 1;
}
}  // namespace

void logosBegin() {
  fsOk = LittleFS.begin(true);
  if (fsOk && !cached(DIR)) LittleFS.mkdir(DIR);
  Serial.printf("[logos] LittleFS %s, %u/%u KB used\n", fsOk ? "ok" : "FAILED",
                fsOk ? (unsigned)(LittleFS.usedBytes() / 1024) : 0,
                fsOk ? (unsigned)(LittleFS.totalBytes() / 1024) : 0);
}

int logosFreeKb() { return fsOk ? freeBytes() / 1024 : 0; }

void clearLogoCache() {
  if (!fsOk) return;
  fs::File dir = LittleFS.open(DIR);
  std::vector<String> names;
  for (fs::File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    names.push_back(String(DIR) + "/" + f.name());
  }
  dir.close();
  for (auto& n : names) LittleFS.remove(n);
  failed.clear();
}

void logosNightly(bool quiet) {
  static uint32_t checkedAt = 0;
  if (!fsOk || !quiet || millis() - checkedAt < 60000) return;
  checkedAt = millis();
  if (!timeIsSet()) return;
  time_t now = time(nullptr);
  struct tm lt;
  localtime_r(&now, &lt);
  if (lt.tm_hour < NIGHT_FROM || lt.tm_hour >= NIGHT_TO || lt.tm_yday == tidiedOn) return;
  tidiedOn = lt.tm_yday;
  tidy(NIGHTLY_FREE, true);
}

void dropLogo(const String& href, int size) {
  if (!fsOk || href.isEmpty()) return;
  String path = cachePath(href, size, false);
  if (cached(path)) LittleFS.remove(path);
}

bool ensureLogo(const String& href, int size, bool onBg) {
  if (!fsOk || href.isEmpty() || size > MAX_SIZE) return false;
  String path = cachePath(href, size, onBg);
  if (cachedForUse(path)) return true;
  if (recentlyFailed(path)) return false;
  if (freeBytes() < MIN_FREE) tidy(MAKE_FREE, false);

  size_t len = 0;
  int code = 0;
  uint8_t* data = fetchBytes(resizerUrl(href, size, true), len, 32768, code);
  if (!data && code == 404) data = fetchBytes(resizerUrl(href, size, false), len, 32768, code);
  if (!data) {
    Serial.printf("[logos] download failed (%d): %s\n", code, href.c_str());
    noteFailure(path);
    return false;
  }

  bool ok = false;
  PNG* png = new (std::nothrow) PNG();  // ~45 KB, so only alive while decoding
  if (png && png->openRAM(data, len, onPngLine) == PNG_SUCCESS) {
    int w = png->getWidth(), h = png->getHeight();
    if (w <= size && h <= size) {
      String tmp = path + ".tmp";
      fs::File f = LittleFS.open(tmp, "w");
      if (f) {
        uint8_t hdr[2] = {(uint8_t)w, (uint8_t)h};
        f.write(hdr, 2);
        DecodeCtx ctx{png, &f, onBg ? BLEND_BG : BLEND_CARD, {}};
        ok = png->decode(&ctx, 0) == PNG_SUCCESS;
        f.close();
        ok = ok && LittleFS.rename(tmp, path);
        if (!ok) LittleFS.remove(tmp);
      }
    }
    png->close();
  }
  delete png;
  free(data);
  Serial.printf("[logos] %s %dpx (%u B png) %s\n", href.c_str(), size, (unsigned)len,
                ok ? "cached" : "FAILED");
  if (!ok) noteFailure(path);
  return ok;
}

void drawLogo(TFT_eSPI& tft, const String& href, int x, int y, int size,
              const String& fallback, bool onBg) {
  fs::File f;
  if (fsOk && !href.isEmpty()) {
    String path = cachePath(href, size, onBg);
    if (cachedForUse(path)) f = LittleFS.open(path, "r");
  }
  if (!f) {
    tft.fillRoundRect(x, y, size, size, size / 5, col::panelHi);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(col::text, col::panelHi);
    tft.drawString(fallback, x + size / 2, y + size / 2 + 1, size >= 64 ? 4 : 2);
    return;
  }
  uint8_t hdr[2];
  f.read(hdr, 2);
  int w = hdr[0], h = hdr[1];
  int ox = x + (size - w) / 2, oy = y + (size - h) / 2;
  if (w < size || h < size) tft.fillRect(x, y, size, size, onBg ? col::bg : col::card);
  uint16_t line[MAX_SIZE];
  for (int r = 0; r < h; r++) {
    if (f.read((uint8_t*)line, w * 2) != (size_t)w * 2) break;
    tft.pushImage(ox, oy + r, w, 1, line);
  }
  f.close();
}
