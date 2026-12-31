#include "net.h"

#include "watchdog.h"
#include "busy.h"
#include "ota.h"

#include <HTTPClient.h>
#include <StreamUtils.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include <atomic>

// Note: certificates aren't verified (setInsecure). Fine for read-only public
// sports data; nothing secret is sent.

namespace {
std::atomic<int> gForeground{0};  // > 0 while a loading screen is up

// One download at a time: each needs ~45 KB for its secure connection. The
// Add game screen loads days in its own task, so two could otherwise overlap.
struct OneAtATime {
  OneAtATime() { xSemaphoreTake(lock(), portMAX_DELAY); }
  ~OneAtATime() { xSemaphoreGive(lock()); }
  static SemaphoreHandle_t lock() {
    static SemaphoreHandle_t l = xSemaphoreCreateMutex();
    return l;
  }
};

// Short timeouts: a download blocks the screen and LEDs' owner (the main
// loop), so a stalled connection must give up quickly. (The library's own
// defaults are 30 s per read and 120 s for the TLS handshake.)
void configure(WiFiClientSecure& client, HTTPClient& http) {
  client.setInsecure();
  client.setHandshakeTimeout(8);  // seconds
  http.setConnectTimeout(5000);
  http.setTimeout(8000);          // per read
}

// One attempt. Returns false with `retry` set for connection-level failures
// (timeouts, refused, TLS), which are worth one more go.
bool fetchOnce(const String& url, JsonDocument& doc, const JsonDocument& filter, bool& retry) {
  retry = false;
  OneAtATime turn;
  if (WiFi.status() != WL_CONNECTED) return false;
  WiFiClientSecure client;
  HTTPClient http;
  configure(client, http);
  http.useHTTP10(true);  // no chunked encoding, so we can stream-parse
  if (!http.begin(client, url)) return false;

  watchdog::feed();  // a slow download is still allowed its full timeouts
  uint32_t t0 = millis();
  int code = http.GET();
  if (code != HTTP_CODE_OK) {
    Serial.printf("[net] %s -> HTTP %d after %lu ms\n", url.c_str(), code, millis() - t0);
    http.end();
    retry = code < 0;
    return false;
  }

  ReadBufferingStream stream(http.getStream(), 512);
  DeserializationError err =
      deserializeJson(doc, stream, DeserializationOption::Filter(filter),
                      DeserializationOption::NestingLimit(24));
  http.end();

  Serial.printf("[net] %s -> %s, kept %u B, %lu ms, heap %u\n", url.c_str(),
                err.c_str(), (unsigned)measureJson(doc), millis() - t0,
                ESP.getFreeHeap());
  if (!err) ota::networkOk();  // a new version's downloads work
  return !err;
}
}  // namespace

NetForeground::NetForeground() { gForeground++; }
NetForeground::~NetForeground() { gForeground--; }

// Spinner for slow background downloads (a loading screen is up otherwise).
struct BusyScope {
  bool on;
  BusyScope() : on(gForeground == 0) { if (on) busy::start(); }
  ~BusyScope() { if (on) busy::end(); }
};

bool fetchJson(const String& url, JsonDocument& doc, const JsonDocument& filter) {
  BusyScope spinner;
  bool retry;
  if (fetchOnce(url, doc, filter, retry)) return true;
  // In the background the next scheduled fetch is the retry: trying again
  // now would only freeze the screen for longer.
  if (!retry || gForeground == 0) return false;
  delay(500);
  doc.clear();
  return fetchOnce(url, doc, filter, retry);
}

int requestJson(const char* method, const String& url, const char* rootCas, const String& bearer,
                const char* contentType, const String& body, JsonDocument& doc, const JsonDocument& filter) {
  OneAtATime turn;
  if (WiFi.status() != WL_CONNECTED) return -1;
  WiFiClientSecure client;
  HTTPClient http;
  configure(client, http);
  client.setCACert(rootCas);  // replaces configure()'s setInsecure
  http.useHTTP10(true);
  if (!http.begin(client, url)) return -1;
  if (bearer.length()) http.addHeader("Authorization", "Bearer " + bearer);
  if (body.length()) http.addHeader("Content-Type", contentType);
  uint32_t t0 = millis();
  int code = http.sendRequest(method, body);
  if (code > 0) {
    ReadBufferingStream stream(http.getStream(), 512);
    DeserializationError err = deserializeJson(doc, stream, DeserializationOption::Filter(filter),
                                               DeserializationOption::NestingLimit(24));
    if (err && code == HTTP_CODE_OK) code = -2;
  }
  http.end();
  // Without what's after the "?": it can hold a key.
  int q = url.indexOf('?');
  Serial.printf("[net] %s %s -> %d, %lu ms, heap %u\n", method, (q < 0 ? url : url.substring(0, q)).c_str(), code,
                millis() - t0, ESP.getFreeHeap());
  return code;
}

uint8_t* fetchBytes(const String& url, size_t& len, size_t maxLen, int& httpCode) {
  BusyScope spinner;
  httpCode = -1;
  OneAtATime turn;
  if (WiFi.status() != WL_CONNECTED) return nullptr;
  WiFiClientSecure client;
  HTTPClient http;
  configure(client, http);
  http.useHTTP10(true);
  if (!http.begin(client, url)) return nullptr;

  httpCode = http.GET();
  if (httpCode != HTTP_CODE_OK) {
    http.end();
    return nullptr;
  }
  int total = http.getSize();
  if (total <= 0 || (size_t)total > maxLen) {
    Serial.printf("[net] %s: bad size %d\n", url.c_str(), total);
    http.end();
    return nullptr;
  }

  uint8_t* buf = (uint8_t*)malloc(total);
  if (!buf) {
    http.end();
    return nullptr;
  }
  WiFiClient* s = http.getStreamPtr();
  size_t got = 0;
  uint32_t lastData = millis();
  while (got < (size_t)total && millis() - lastData < 10000) {
    int avail = s->available();
    if (avail > 0) {
      got += s->read(buf + got, min((size_t)avail, total - got));
      lastData = millis();
    } else if (!s->connected()) {
      break;
    } else {
      delay(2);
    }
  }
  http.end();
  if (got != (size_t)total) {
    free(buf);
    return nullptr;
  }
  len = got;
  return buf;
}
