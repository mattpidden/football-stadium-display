#pragma once
#include <Arduino.h>
#define UPDATE_SIZE_UNKNOWN 0xFFFFFFFF
// There's no flash to write, so an install stops here with a message.
class UpdateClass {
 public:
  bool begin(size_t) { return false; }
  size_t write(uint8_t*, size_t) { return 0; }
  bool end(bool = false) { return false; }
  void abort() {}
  const char* errorString() { return "this is the simulator"; }
};
extern UpdateClass Update;
