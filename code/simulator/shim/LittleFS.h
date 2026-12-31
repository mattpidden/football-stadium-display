#pragma once
#include <Arduino.h>
#include <sys/stat.h>
#include <utime.h>
#include <memory>
#include <string>
#include <vector>
// The logo cache's flash filesystem: files in simulator/data/files/.
namespace fs {
class File {
 public:
  size_t write(const uint8_t* b, size_t n) { return p ? fwrite(b, 1, n, p.get()) : 0; }
  size_t read(uint8_t* b, size_t n) { return p ? fread(b, 1, n, p.get()) : 0; }
  void close() { p.reset(); names.clear(); }
  explicit operator bool() const { return p || isDir || !leaf.empty(); }
  const char* name() const { return leaf.c_str(); }
  File openNextFile();

 private:
  friend class LittleFSFS;
  std::shared_ptr<FILE> p;
  bool isDir = false;
  std::string leaf;
  std::vector<std::string> names;
};
class LittleFSFS {
 public:
  bool begin(bool format = false);
  bool mkdir(const String& path);
  bool remove(const String& path);
  bool rename(const String& from, const String& to);
  bool exists(const String& path);
  File open(const String& path, const char* mode = "r");
  size_t usedBytes();
  size_t totalBytes() { return 896 * 1024; }
};
}  // namespace fs
extern fs::LittleFSFS LittleFS;
// The firmware checks files with stat("/littlefs/..."): point it at the folder.
int simStat(const char* path, struct stat* st);
int simUtime(const char* path, const struct utimbuf* t);
#define stat(path, st) simStat(path, st)
#define utime(path, t) simUtime(path, t)
