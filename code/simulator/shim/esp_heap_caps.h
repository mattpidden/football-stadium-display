#pragma once
#include <Arduino.h>
inline int heap_caps_register_failed_alloc_callback(void (*)(size_t, uint32_t, const char*)) { return 0; }
