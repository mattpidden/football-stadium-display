#include "logos.h"

#include <LittleFS.h>
#include <PNGdec.h>

#include <sys/stat.h>

#include <new>
#include <vector>

#include "net.h"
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
  return "https://a.espncdn.com/combiner/i?img=" + path + "&w=" + size + "&h=" + size;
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

bool ensureLogo(const String& href, int size, bool onBg) {
  if (!fsOk || href.isEmpty() || size > MAX_SIZE) return false;
  String path = cachePath(href, size, onBg);
  if (cached(path)) return true;
  if (recentlyFailed(path)) return false;
  if (LittleFS.totalBytes() - LittleFS.usedBytes() < 64 * 1024) clearLogoCache();

  size_t len = 0;
  int code = 0;
  uint8_t* data = fetchBytes(resizerUrl(href, size, true), len, 32768, code);
  if (!data && code == 404) data = fetchBytes(resizerUrl(href, size, false), len, 32768, code);
  if (!data) {
    Serial.printf("[logos] download failed (%d): %s\n", code, href.c_str());
    if (failed.size() < 32) failed.push_back({path, millis()});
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
  if (!ok && failed.size() < 32) failed.push_back({path, millis()});
  return ok;
}

void drawLogo(TFT_eSPI& tft, const String& href, int x, int y, int size,
              const String& fallback, bool onBg) {
  fs::File f;
  if (fsOk && !href.isEmpty()) {
    String path = cachePath(href, size, onBg);
    if (cached(path)) f = LittleFS.open(path, "r");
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
