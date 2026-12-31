#pragma once
#include <Arduino.h>
#include <Client.h>
#include <memory>
#include <string>
// Pretend Wi-Fi: a made-up list of networks. Real downloads use the Mac's
// internet connection (see HTTPClient.h).
typedef enum {
  WL_IDLE_STATUS = 0, WL_NO_SSID_AVAIL = 1, WL_SCAN_COMPLETED = 2, WL_CONNECTED = 3,
  WL_CONNECT_FAILED = 4, WL_CONNECTION_LOST = 5, WL_DISCONNECTED = 6
} wl_status_t;
enum { WIFI_AUTH_OPEN = 0, WIFI_AUTH_WPA2_PSK = 3 };
enum { WIFI_STA = 1 };
class WiFiClass {
 public:
  void persistent(bool) {}
  void mode(int) {}
  void setAutoReconnect(bool) {}
  void begin(const char* ssid, const char* pass = nullptr);
  void disconnect();
  void reconnect() {}
  wl_status_t status();
  bool isConnected() { return status() == WL_CONNECTED; }
  int scanNetworks();
  void scanDelete() {}
  String SSID();
  String SSID(int i);
  int32_t RSSI(int i);
  int encryptionType(int i);
  IPAddress localIP() { return IPAddress(192, 168, 1, 50); }
};
extern WiFiClass WiFi;

// A finished download, read back as if it were arriving.
class WiFiClient : public Stream {
 public:
  int available() override { return (int)(body.size() - pos); }
  int read() override { return pos < body.size() ? (uint8_t)body[pos++] : -1; }
  int peek() override { return pos < body.size() ? (uint8_t)body[pos] : -1; }
  int read(uint8_t* b, size_t n) {
    n = std::min(n, body.size() - pos);
    memcpy(b, body.data() + pos, n);
    pos += n;
    return n ? (int)n : -1;
  }
  size_t readBytes(char* b, size_t n) override { int r = read((uint8_t*)b, n); return r < 0 ? 0 : r; }
  size_t write(uint8_t) override { return 0; }
  void flush() override {}
  bool connected() { return pos < body.size(); }
  void stop() { body.clear(); pos = 0; }
  std::string body;
  size_t pos = 0;
};
