#pragma once
#include <WiFi.h>
class WiFiClientSecure : public WiFiClient {
 public:
  void setInsecure() {}  // the Mac checks certificates anyway
  void setCACert(const char*) {}
  void setHandshakeTimeout(unsigned long) {}
};
