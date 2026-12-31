#pragma once
#include <WiFi.h>
#include <map>
#include <string>
#include <vector>
#define HTTP_CODE_OK 200
// Real HTTPS requests, made with the Mac's own curl library.
class HTTPClient {
 public:
  void useHTTP10(bool) {}
  void setConnectTimeout(int ms) { connectMs = ms; }
  void setTimeout(uint16_t ms) { readMs = ms; }
  void setUserAgent(const String& s) { agent = s.c_str(); }
  void addHeader(const String& k, const String& v) { headers.push_back((k + ": " + v).c_str()); }
  void collectHeaders(const char* keys[], size_t n) { (void)keys; (void)n; }  // keeps them all
  String header(const char* name);
  bool begin(WiFiClient& c, const String& u) { client = &c; url = u.c_str(); return true; }
  int GET() { return sendRequest("GET"); }
  int sendRequest(const char* method, const String& body = String());
  int getSize() { return size; }
  WiFiClient& getStream() { return *client; }
  WiFiClient* getStreamPtr() { return client; }
  void end() { if (client) client->stop(); }

 private:
  WiFiClient* client = nullptr;
  std::string url, agent = "ESP32HTTPClient";
  std::vector<std::string> headers;
  std::map<std::string, std::string> reply;
  int connectMs = 5000, readMs = 5000, size = -1;
};
