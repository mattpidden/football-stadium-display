#pragma once
// What FastLED needs to know about this "board". Replaces its own stub header.
#define __INC_LED_SYSDEFS_STUB_H
#ifndef FASTLED_STUB_IMPL
#define FASTLED_STUB_IMPL
#endif
#include <Arduino.h>
#define F_CPU 1000000000
#define FASTLED_HAS_MILLIS
typedef volatile uint32_t RoReg;
typedef volatile uint32_t RwReg;
