#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

// HTTPS GET + streaming JSON parse. Only fields marked `true` in `filter` are
// kept, so a 300 KB response costs a few hundred bytes of RAM: the rest is
// discarded as it arrives, never buffered.
bool fetchJson(const String& url, JsonDocument& doc, const JsonDocument& filter);

// Any other kind of request, with the server's certificate checked against
// `rootCas`. `bearer` and `body` may be empty. Returns the HTTP status (below 0:
// it couldn't connect, or the reply made no sense) and the reply, filtered.
int requestJson(const char* method, const String& url, const char* rootCas, const String& bearer,
                const char* contentType, const String& body, JsonDocument& doc, const JsonDocument& filter);

// While one of these is in scope (a loading screen is up), a download that
// fails to connect is tried once more. Otherwise it isn't: the next scheduled
// fetch tries again, without freezing the screen meanwhile.
struct NetForeground {
  NetForeground();
  ~NetForeground();
};

// HTTPS GET of a small binary (e.g. a logo PNG) into a malloc'd buffer.
// Returns nullptr on failure or if larger than maxLen. Caller must free().
uint8_t* fetchBytes(const String& url, size_t& len, size_t maxLen, int& httpCode);
