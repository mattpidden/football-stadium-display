// The pretend board: clock, pins, tasks, serial port, settings and file
// storage, and the display and touch chips on the SPI bus.
#include <Arduino.h>
#include <FastLED.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <SPI.h>
#include <Update.h>
#undef stat

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <random>
#include <thread>

#include <crt_externs.h>
#include <mach-o/dyld.h>
#include <spawn.h>
#include <unistd.h>

#include "sim.h"

namespace stdfs = std::filesystem;
using Clock = std::chrono::steady_clock;

HardwareSerial Serial;
EspClass ESP;
SPIClass SPI;
UpdateClass Update;
SimLeds simLeds;
fs::LittleFSFS LittleFS;

// ------------------------------------------------------------------- clock --
static const Clock::time_point t0 = Clock::now();
extern "C" {
uint32_t millis() {
  return (uint32_t)std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();
}
uint32_t micros() {
  return (uint32_t)std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - t0).count();
}
void delay(uint32_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
void yield() { std::this_thread::yield(); }
}
void delayMicroseconds(uint32_t us) { std::this_thread::sleep_for(std::chrono::microseconds(us)); }
void configTzTime(const char* tz, const char*, const char*, const char*) {
  setenv("TZ", tz, 1);  // the Mac's clock is already right
  tzset();
}

static std::mt19937& rng() {
  thread_local std::mt19937 g{std::random_device{}()};
  return g;
}
long random(long hi) { return hi > 0 ? (long)(rng()() % (unsigned long)hi) : 0; }
long random(long lo, long hi) { return lo >= hi ? lo : lo + random(hi - lo); }

// Number formatting the ESP32's C library has and the Mac's doesn't.
extern "C" {
char* itoa(int v, char* out, int base) { return ltoa(v, out, base); }
char* utoa(unsigned v, char* out, int base) { return ultoa(v, out, base); }
}
uint16_t XY(uint8_t, uint8_t) { return 0; }  // FastLED's matrix helpers want one; unused

// ------------------------------------------------------------------- tasks --
struct SimMutex { std::mutex m; };
SemaphoreHandle_t xSemaphoreCreateMutex() { return new SimMutex; }
int xSemaphoreTake(SemaphoreHandle_t m, uint32_t) { m->m.lock(); return 1; }
int xSemaphoreGive(SemaphoreHandle_t m) { m->m.unlock(); return 1; }
void vTaskDelay(uint32_t ms) { delay(ms); }
int xTaskCreatePinnedToCore(void (*fn)(void*), const char*, uint32_t, void* arg, unsigned,
                            TaskHandle_t*, int) {
  std::thread(fn, arg).detach();
  return 1;
}
static std::recursive_mutex critical;
void simEnterCritical() { critical.lock(); }
void simExitCritical() { critical.unlock(); }

// ----------------------------------------------------------------- display --
// An ST7796 screen controller: takes the same commands the real one gets, and
// keeps its 320x480 picture memory.
namespace {
constexpr int COLS = 320, ROWS = 480;
std::atomic<uint8_t> pins[64];
std::atomic<uint8_t> blLevel{255};

struct Panel {
  uint16_t ram[ROWS][COLS] = {};
  std::atomic<uint32_t> drawn{0};
  uint8_t cmd = 0, madctl = 0;
  int argN = 0;
  uint8_t arg[4] = {};
  int xs = 0, xe = 0, ys = 0, ye = 0, x = 0, y = 0;
  bool high = true, dummy = false;
  uint8_t hi = 0;

  uint16_t* at(int px, int py) {
    int c = px, r = py;
    if (madctl & 0x20) std::swap(c, r);
    if (madctl & 0x40) c = COLS - 1 - c;
    if (madctl & 0x80) r = ROWS - 1 - r;
    return c >= 0 && c < COLS && r >= 0 && r < ROWS ? &ram[r][c] : nullptr;
  }
  void next() {
    if (++x > xe) {
      x = xs;
      if (++y > ye) y = ys;
    }
  }
  uint8_t command(uint8_t c) {
    cmd = c, argN = 0;
    if (c == 0x2C || c == 0x2E) x = xs, y = ys, high = true, dummy = c == 0x2E;
    return 0;
  }
  uint8_t data(uint8_t b) {
    switch (cmd) {
      case 0x2A: case 0x2B:  // column / row window
        if (argN < 4) arg[argN++] = b;
        if (argN == 4) {
          int s = arg[0] << 8 | arg[1], e = arg[2] << 8 | arg[3];
          if (cmd == 0x2A) xs = s, xe = e; else ys = s, ye = e;
        }
        break;
      case 0x36: madctl = b; break;
      case 0x2C:  // pixels in
        if (high) hi = b;
        else {
          if (uint16_t* p = at(x, y)) *p = hi << 8 | b;
          next();
          drawn.fetch_add(1, std::memory_order_relaxed);
        }
        high = !high;
        break;
      case 0x2E: {  // pixels out, after one dummy byte
        if (dummy) { dummy = false; break; }
        uint16_t* p = at(x, y);
        uint16_t v = p ? *p : 0;
        uint8_t out = high ? v >> 8 : v & 0xFF;
        if (!high) next();
        high = !high;
        return out;
      }
    }
    return 0;
  }
} panel;

// ------------------------------------------------------------------- touch --
std::mutex touchLock;
bool finger = false;
int fingerX = 0, fingerY = 0;
Clock::time_point downAt, upAt;

// An XPT2046: each request byte starts a reading, clocked out of the next two.
struct TouchChip {
  uint16_t shift = 0;
  uint8_t transfer(uint8_t b) {
    uint8_t out = shift >> 8;
    shift <<= 8;
    if (b & 0x80) shift = reading(b >> 4 & 7) << 3;
    return out;
  }
  static uint16_t reading(int channel) {
    std::lock_guard<std::mutex> g(touchLock);
    // A quick trackpad tap is shorter than any real press: hold it a moment.
    bool down = finger || (downAt.time_since_epoch().count() &&
                           Clock::now() - downAt < std::chrono::milliseconds(90));
    switch (channel) {
      case 5: return down ? 300 + (int)((fingerX + 0.5) * 3300 / sim::W) : 0;
      case 1: return down ? 300 + (int)((fingerY + 0.5) * 3300 / sim::H) : 0;
      case 3: return down ? 1500 : 0;     // Z1
      case 4: return down ? 2500 : 4095;  // Z2
    }
    return 0;
  }
} touchChip;
// What a calibration of that touch panel gives (offset, span, ..., no flips).
const uint16_t TOUCH_CAL[5] = {300, 3300, 300, 3300, 0};
}  // namespace

// Pin numbers from platformio.ini.
uint8_t SPIClass::transfer(uint8_t b) {
  if (!pins[TOUCH_CS]) return touchChip.transfer(b);
  if (pins[TFT_CS]) return 0;
  return pins[TFT_DC] ? panel.data(b) : panel.command(b);
}
void pinMode(uint8_t, uint8_t) {}
void digitalWrite(uint8_t pin, uint8_t v) {
  if (pin >= 64) return;
  pins[pin] = v;
  if (pin == TFT_BL) blLevel = v ? 255 : 0;
}
int digitalRead(uint8_t pin) { return pin < 64 ? pins[pin].load() : 0; }
void ledcSetup(uint8_t, double, uint8_t) {}
void ledcAttachPin(uint8_t, uint8_t) {}
void ledcWrite(uint8_t, uint32_t duty) { blLevel = duty > 255 ? 255 : duty; }  // only the backlight

namespace sim {
uint32_t copyScreen(uint32_t* out) {
  uint32_t n = panel.drawn.load();
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++) {
      uint16_t c = panel.ram[ROWS - 1 - x][COLS - 1 - y];
      uint32_t r = c >> 11, g = c >> 5 & 63, b = c & 31;
      *out++ = (r << 3 | r >> 2) | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2) << 16 | 0xFF000000;
    }
  return n;
}
uint8_t backlight() { return blLevel; }
void touchDown(int x, int y) {
  std::lock_guard<std::mutex> g(touchLock);
  if (!finger) downAt = Clock::now();
  finger = true, fingerX = constrain(x, 0, W - 1), fingerY = constrain(y, 0, H - 1);
}
void touchUp() {
  std::lock_guard<std::mutex> g(touchLock);
  finger = false;
}
}  // namespace sim

// -------------------------------------------------------------- LED strips --
static std::mutex ledLock;
static std::vector<sim::Led> strips[64];
void simShowStrip(int pin, const CRGB* px, int n, uint8_t brightness) {
  std::lock_guard<std::mutex> g(ledLock);
  auto& s = strips[pin];
  s.resize(n);
  for (int i = 0; i < n; i++) {
    CRGB c = px[i];
    if (brightness < 255) c.nscale8(brightness);
    s[i] = {c.r, c.g, c.b};
  }
}
int sim::copyStrip(int pin, Led* out, int max) {
  std::lock_guard<std::mutex> g(ledLock);
  int n = std::min<int>(max, strips[pin].size());
  std::copy_n(strips[pin].begin(), n, out);
  return n;
}

// ------------------------------------------------------------- serial port --
static std::mutex serialLock;
static std::deque<char> serialIn;
void sim::serialInput(const std::string& line) {
  std::lock_guard<std::mutex> g(serialLock);
  serialIn.insert(serialIn.end(), line.begin(), line.end());
  serialIn.push_back('\n');
}
int HardwareSerial::available() {
  std::lock_guard<std::mutex> g(serialLock);
  return serialIn.size();
}
int HardwareSerial::peek() {
  std::lock_guard<std::mutex> g(serialLock);
  return serialIn.empty() ? -1 : (uint8_t)serialIn.front();
}
int HardwareSerial::read() {
  std::lock_guard<std::mutex> g(serialLock);
  if (serialIn.empty()) return -1;
  uint8_t c = serialIn.front();
  serialIn.pop_front();
  return c;
}
size_t HardwareSerial::write(const uint8_t* b, size_t n) {
  n = fwrite(b, 1, n, stdout);
  fflush(stdout);
  return n;
}

// ----------------------------------------------------------------- storage --
std::string sim::dataDir;
static std::string settingsDir() { return sim::dataDir + "/settings"; }
static std::string filesDir() { return sim::dataDir + "/files"; }

void sim::initData(const char* dir) {
  dataDir = dir;
  std::error_code e;
  stdfs::create_directories(settingsDir(), e);
  stdfs::create_directories(filesDir(), e);
  if (e) {
    fprintf(stderr, "Can't create %s: %s\n", dir, e.message().c_str());
    exit(1);
  }
  Preferences p;
  p.begin("touch", false);
  if (!p.getBytesLength("cal")) {
    p.putBytes("cal", TOUCH_CAL, sizeof TOUCH_CAL);
    p.putInt("rot", 3);
  }
}
void sim::eraseData() {
  std::error_code e;
  stdfs::remove_all(settingsDir(), e);
  stdfs::remove_all(filesDir(), e);
}
void sim::restart() {
  char path[4096];
  uint32_t n = sizeof path;
  fflush(stdout);
  pid_t pid;
  if (_NSGetExecutablePath(path, &n) == 0) {
    // Replace this process, so the terminal it was started from stays attached.
    posix_spawnattr_t a;
    posix_spawnattr_init(&a);
    posix_spawnattr_setflags(&a, POSIX_SPAWN_SETEXEC);
    posix_spawn(&pid, path, nullptr, &a, *_NSGetArgv(), *_NSGetEnviron());
  }
  _exit(1);
}
void EspClass::restart() {
  sim::restart();
  abort();
}

bool Preferences::begin(const char* ns, bool readOnly) {
  dir = settingsDir() + "/" + ns, ro = readOnly;
  std::error_code e;
  if (stdfs::is_directory(dir, e)) return true;
  if (ro) return false;  // like the ESP32: nothing saved under this name yet
  return stdfs::create_directories(dir, e);
}
bool Preferences::clear() {
  std::error_code e;
  for (auto& f : stdfs::directory_iterator(dir, e)) stdfs::remove(f.path(), e);
  return true;
}
bool Preferences::remove(const char* key) {
  std::error_code e;
  return stdfs::remove(dir + "/" + key, e);
}
size_t Preferences::getBytesLength(const char* key) {
  std::error_code e;
  auto n = stdfs::file_size(dir + "/" + key, e);
  return e ? 0 : n;
}
size_t Preferences::getBytes(const char* key, void* buf, size_t max) {
  size_t n = getBytesLength(key);
  if (!n || n > max) return 0;
  std::ifstream f(dir + "/" + key, std::ios::binary);
  return f.read((char*)buf, n) ? n : 0;
}
size_t Preferences::putBytes(const char* key, const void* buf, size_t len) {
  if (ro) return 0;
  std::ofstream f(dir + "/" + key, std::ios::binary);
  return f.write((const char*)buf, len) ? len : 0;
}
String Preferences::getString(const char* key, const String& d) {
  std::ifstream f(dir + "/" + key, std::ios::binary);
  if (!f) return d;
  return String(std::string(std::istreambuf_iterator<char>(f), {}).c_str());
}

static std::string real(const String& p) { return filesDir() + p.c_str(); }
int simStat(const char* path, struct stat* st) {
  constexpr const char* ROOT = "/littlefs";
  if (strncmp(path, ROOT, strlen(ROOT)) == 0) path += strlen(ROOT);
  return stat((filesDir() + path).c_str(), st);
}
int simUtime(const char* path, const struct utimbuf* t) {
  return (utime)((filesDir() + (path + strlen("/littlefs"))).c_str(), t);
}
namespace fs {
bool LittleFSFS::begin(bool) { return true; }
bool LittleFSFS::mkdir(const String& p) { std::error_code e; return stdfs::create_directories(real(p), e); }
bool LittleFSFS::remove(const String& p) { std::error_code e; return stdfs::remove(real(p), e); }
bool LittleFSFS::rename(const String& a, const String& b) {
  std::error_code e;
  stdfs::rename(real(a), real(b), e);
  return !e;
}
bool LittleFSFS::exists(const String& p) { std::error_code e; return stdfs::exists(real(p), e); }
size_t LittleFSFS::usedBytes() {
  size_t n = 0;
  std::error_code e;
  for (auto& f : stdfs::recursive_directory_iterator(filesDir(), e))
    if (f.is_regular_file(e)) n += (f.file_size(e) + 4095) / 4096 * 4096;  // whole flash blocks
  return n + 4 * 4096;                           // and the folders
}
File LittleFSFS::open(const String& p, const char* mode) {
  File f;
  std::error_code e;
  std::string path = real(p);
  if (stdfs::is_directory(path, e)) {
    f.isDir = true;
    for (auto& i : stdfs::directory_iterator(path, e)) f.names.push_back(i.path().filename().string());
  } else if (FILE* h = fopen(path.c_str(), *mode == 'w' ? "wb" : "rb")) {
    f.p = std::shared_ptr<FILE>(h, fclose);
    f.leaf = stdfs::path(path).filename().string();
  }
  return f;
}
File File::openNextFile() {  // only the name is used
  File f;
  if (!names.empty()) f.leaf = names.back(), names.pop_back();
  return f;
}
}  // namespace fs
