#pragma once
// Stand-in for the ESP32's Arduino core, for running the firmware on a Mac.
// String, Print, Stream and IPAddress are the real ones from the installed core.
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <algorithm>
#include <cmath>
#include <type_traits>

#include "pgmspace.h"
#include "stdlib_noniso.h"

using std::abs;
using std::isinf;
using std::isnan;
using std::max;
using std::min;
using std::round;
// uint32_t is `unsigned long` on the ESP32 but `unsigned int` here, so some
// calls that match there mix types here.
template <class A, class B>
constexpr typename std::common_type<A, B>::type min(const A& a, const B& b) { return b < a ? b : a; }
template <class A, class B>
constexpr typename std::common_type<A, B>::type max(const A& a, const B& b) { return a < b ? b : a; }

typedef bool boolean;
typedef uint8_t byte;
typedef unsigned int word;

#define PI 3.1415926535897932384626433832795
#define HALF_PI 1.5707963267948966192313216916398
#define TWO_PI 6.283185307179586476925286766559
#define DEG_TO_RAD 0.017453292519943295769236907684886
#define RAD_TO_DEG 57.295779513082320876798154814105
#define HIGH 1
#define LOW 0
#define INPUT 1
#define OUTPUT 3
#define LSBFIRST 0
#define MSBFIRST 1
#define constrain(v, lo, hi) ((v) < (lo) ? (lo) : ((v) > (hi) ? (hi) : (v)))
#define bitRead(v, b) (((v) >> (b)) & 1)
#define digitalPinToBitMask(P) (0)
#define digitalPinToPort(P) (0)
#define portOutputRegister(P) (0)
#define portInputRegister(P) (0)
#define IRAM_ATTR
#define SET_LOOP_TASK_STACK_SIZE(n)

extern "C" {
uint32_t millis();
uint32_t micros();
void delay(uint32_t ms);
void yield();
}
void delayMicroseconds(uint32_t us);
void pinMode(uint8_t pin, uint8_t mode);
void digitalWrite(uint8_t pin, uint8_t v);
int digitalRead(uint8_t pin);
long random(long hi);
long random(long lo, long hi);
void ledcSetup(uint8_t channel, double hz, uint8_t bits);
void ledcAttachPin(uint8_t pin, uint8_t channel);
void ledcWrite(uint8_t channel, uint32_t duty);
void configTzTime(const char* tz, const char* s1, const char* s2 = nullptr, const char* s3 = nullptr);

#include "WString.h"
#include "Stream.h"
#include "IPAddress.h"

// The USB serial port: prints to the terminal, reads lines typed there.
class HardwareSerial : public Stream {
 public:
  void begin(unsigned long) {}
  int available() override;
  int read() override;
  int peek() override;
  void flush() override {}
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* b, size_t n) override;
  using Print::write;
};
extern HardwareSerial Serial;

class EspClass {
  // To try out running low on memory: SIM_HEAP_KB=60 make run
  static uint32_t simHeap(uint32_t normal) {
    const char* kb = getenv("SIM_HEAP_KB");
    return kb ? min(normal, (uint32_t)atoi(kb) * 1024) : normal;
  }

 public:
  uint32_t getFreeHeap() { return simHeap(180000); }
  uint32_t getMinFreeHeap() { return getFreeHeap(); }
  uint32_t getMaxAllocHeap() { return simHeap(100000); }
  uint64_t getEfuseMac() { return 0x010000AD5151ULL; }  // chip ID 5151AD000001
  [[noreturn]] void restart();
};
extern EspClass ESP;

// The few FreeRTOS calls the firmware makes.
typedef struct SimMutex* SemaphoreHandle_t;
typedef void* TaskHandle_t;
struct portMUX_TYPE { int unused; };
#define portMUX_INITIALIZER_UNLOCKED {0}
#define portMAX_DELAY 0xffffffffu
#define pdMS_TO_TICKS(ms) (ms)
SemaphoreHandle_t xSemaphoreCreateMutex();
int xSemaphoreTake(SemaphoreHandle_t m, uint32_t ticks);
int xSemaphoreGive(SemaphoreHandle_t m);
void vTaskDelay(uint32_t ticks);
#define pdPASS 1
inline void vTaskDelete(void*) {}  // the thread ends when the task's function returns
inline unsigned uxTaskGetStackHighWaterMark(void*) { return 0; }
int xTaskCreatePinnedToCore(void (*fn)(void*), const char* name, uint32_t stack, void* arg,
                            unsigned prio, TaskHandle_t* out, int core);
void simEnterCritical();
void simExitCritical();
#define portENTER_CRITICAL(m) simEnterCritical()
#define portEXIT_CRITICAL(m) simExitCritical()

void setup();
void loop();
