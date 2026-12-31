#pragma once
// Flash data is ordinary memory here. Reads keep the pointed-to type, so a
// table of (64-bit) pointers reads back whole.
#include <stdint.h>
#include <string.h>
#define PROGMEM
#define PGM_P const char*
#define PGM_VOID_P const void*
#define PSTR(s) (s)
#define pgm_read_byte(a) (*(const uint8_t*)(a))
#define pgm_read_word(a) (*(const uint16_t*)(a))
#define pgm_read_dword(a) (*(a))
#define pgm_read_ptr(a) (*(a))
#define pgm_read_float(a) (*(const float*)(a))
#define memcpy_P memcpy
#define memcmp_P memcmp
#define strcpy_P strcpy
#define strncpy_P strncpy
#define strcat_P strcat
#define strcmp_P strcmp
#define strncmp_P strncmp
#define strlen_P strlen
#define strstr_P strstr
#define snprintf_P snprintf
#define vsnprintf_P vsnprintf
