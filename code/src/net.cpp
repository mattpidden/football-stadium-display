#include "net.h"

#include <HTTPClient.h>
#include <StreamUtils.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

// Note: certificates aren't verified (setInsecure). Fine for read-only public
// sports data; nothing secret is sent.

namespace {
// One attempt. Returns false with `retry` set for connection-level failures
// (timeouts, refused, TLS), which are worth one more go.
bool fetchOnce(const String& url, JsonDocument& doc, const JsonDocument& filter, bool& retry) {
  retry = false;
  if (WiFi.status() != WL_CONNECTED) return false;
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.useHTTP10(true);  // no chunked encoding, so we can stream-parse
  http.setTimeout(15000);
  if (!http.begin(client, url)) return false;

  uint32_t t0 = millis();
  int code = http.GET();
  if (code != HTTP_CODE_OK) {
    Serial.printf("[net] %s -> HTTP %d\n", url.c_str(), code);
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
  return !err;
}
}  // namespace

bool fetchJson(const String& url, JsonDocument& doc, const JsonDocument& filter) {
  bool retry;
  if (fetchOnce(url, doc, filter, retry)) return true;
  if (!retry) return false;
  delay(500);
  doc.clear();
  return fetchOnce(url, doc, filter, retry);
}

uint8_t* fetchBytes(const String& url, size_t& len, size_t maxLen, int& httpCode) {
  httpCode = -1;
  if (WiFi.status() != WL_CONNECTED) return nullptr;
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.useHTTP10(true);
  http.setTimeout(10000);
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
