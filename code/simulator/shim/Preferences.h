#pragma once
#include <Arduino.h>
#include <string>
// Settings storage: one small file per value, in simulator/data/settings/.
class Preferences {
 public:
  bool begin(const char* ns, bool readOnly = false);
  void end() {}
  bool clear();
  bool remove(const char* key);
  size_t getBytesLength(const char* key);
  size_t getBytes(const char* key, void* buf, size_t max);
  size_t putBytes(const char* key, const void* buf, size_t len);
  int32_t getInt(const char* k, int32_t d = 0) { return get(k, d); }
  size_t putInt(const char* k, int32_t v) { return putBytes(k, &v, sizeof v); }
  uint32_t getUInt(const char* k, uint32_t d = 0) { return get(k, d); }
  size_t putUInt(const char* k, uint32_t v) { return putBytes(k, &v, sizeof v); }
  uint8_t getUChar(const char* k, uint8_t d = 0) { return get(k, d); }
  size_t putUChar(const char* k, uint8_t v) { return putBytes(k, &v, sizeof v); }
  bool getBool(const char* k, bool d = false) { return get<uint8_t>(k, d) != 0; }
  size_t putBool(const char* k, bool v) { return putUChar(k, v); }
  String getString(const char* key, const String& d = String());
  size_t putString(const char* key, const String& v) { return putBytes(key, v.c_str(), v.length()); }

 private:
  template <class T> T get(const char* k, T d) {
    T v;
    return getBytesLength(k) == sizeof v && getBytes(k, &v, sizeof v) == sizeof v ? v : d;
  }
  std::string dir;
  bool ro = false;
};
