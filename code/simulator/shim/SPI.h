#pragma once
#include <Arduino.h>
// The SPI bus: every byte the graphics library sends goes to the pretend
// display or touch chip (hardware.cpp), whichever is selected.
#define SPI_HAS_TRANSACTION 1
#define SPI_MODE0 0
#define SPI_MODE3 3
struct SPISettings {
  SPISettings() {}
  SPISettings(uint32_t, uint8_t, uint8_t) {}
};
class SPIClass {
 public:
  void begin(int = -1, int = -1, int = -1, int = -1) {}
  void end() {}
  void beginTransaction(const SPISettings&) {}
  void endTransaction() {}
  void setFrequency(uint32_t) {}
  void setHwCs(bool) {}
  uint8_t transfer(uint8_t b);
  uint16_t transfer16(uint16_t w) {
    uint16_t hi = transfer(w >> 8);
    return hi << 8 | transfer(w & 0xFF);
  }
};
extern SPIClass SPI;
