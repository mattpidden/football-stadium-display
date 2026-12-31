// Pretend Wi-Fi networks, and real downloads through the Mac's curl library.
#include <HTTPClient.h>
#include <WiFi.h>
#include <curl/curl.h>

#include <atomic>
#include <mutex>

#include "sim.h"

WiFiClass WiFi;

namespace {
struct Net { const char* name; int rssi; bool secure; };
const Net NETS[] = {
    {"Home Wi-Fi", -48, true},            // any password works
    {"Guest (no password)", -58, false},
    {"Wrong password test", -63, true},   // always refuses
    {"Out of range test", -86, true},     // never found when joining
    {"Coffee shop", -71, false},
    {"Neighbour 5G", -77, true},
    {"A network with a really long name", -80, true},
};
constexpr int NET_COUNT = sizeof NETS / sizeof NETS[0];
std::mutex lock;
std::string joining;
uint32_t joinAt = 0;
std::atomic<bool> routerOn{true};
}  // namespace

void sim::setWifi(bool on) { routerOn = on; }
bool sim::wifiOn() { return routerOn; }

void WiFiClass::begin(const char* ssid, const char*) {
  std::lock_guard<std::mutex> g(lock);
  joining = ssid;
  joinAt = millis();
}
void WiFiClass::disconnect() {
  std::lock_guard<std::mutex> g(lock);
  joining.clear();
}
wl_status_t WiFiClass::status() {
  std::lock_guard<std::mutex> g(lock);
  if (joining.empty() || millis() - joinAt < 1200) return WL_DISCONNECTED;
  if (!routerOn || joining == "Out of range test") return WL_NO_SSID_AVAIL;
  if (joining == "Wrong password test") return WL_CONNECT_FAILED;
  return WL_CONNECTED;
}
int WiFiClass::scanNetworks() {
  delay(1500);
  return routerOn ? NET_COUNT : 0;
}
String WiFiClass::SSID() {
  std::lock_guard<std::mutex> g(lock);
  return joining.c_str();
}
String WiFiClass::SSID(int i) { return NETS[i].name; }
int32_t WiFiClass::RSSI(int i) { return NETS[i].rssi; }
int WiFiClass::encryptionType(int i) { return NETS[i].secure ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN; }

static std::string lower(std::string s) {
  for (auto& c : s) c = tolower((unsigned char)c);
  return s;
}
static size_t onBody(char* p, size_t s, size_t n, void* out) {
  ((std::string*)out)->append(p, s * n);
  return s * n;
}
static size_t onHeader(char* p, size_t s, size_t n, void* out) {
  std::string l(p, s * n);
  size_t c = l.find(':');
  if (c != std::string::npos) {
    size_t a = l.find_first_not_of(" \t", c + 1), b = l.find_last_not_of("\r\n \t");
    (*(std::map<std::string, std::string>*)out)[lower(l.substr(0, c))] =
        a == std::string::npos || b < a ? "" : l.substr(a, b - a + 1);
  }
  return s * n;
}

String HTTPClient::header(const char* name) { return reply[lower(name)].c_str(); }

int HTTPClient::sendRequest(const char* method, const String& body) {
  size = -1;
  reply.clear();
  client->stop();
  if (WiFi.status() != WL_CONNECTED) return -1;
  static std::once_flag once;
  std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
  // SIM_SLOW=1500 adds that many ms to every download, to feel like the real board.
  static const char* slow = getenv("SIM_SLOW");
  if (slow) delay(atoi(slow));
  CURL* c = curl_easy_init();
  if (!c) return -1;
  curl_slist* h = nullptr;
  for (auto& x : headers) h = curl_slist_append(h, x.c_str());
  curl_easy_setopt(c, CURLOPT_URL, url.c_str());
  if (strcmp(method, "GET") != 0) {
    curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, method);
    curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE, (long)body.length());
    curl_easy_setopt(c, CURLOPT_COPYPOSTFIELDS, body.c_str());
  }
  curl_easy_setopt(c, CURLOPT_USERAGENT, agent.c_str());
  curl_easy_setopt(c, CURLOPT_HTTPHEADER, h);
  curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT_MS, (long)connectMs);
  curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1L);  // give up when nothing arrives for this long
  curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, (long)max(1, readMs / 1000));
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, onBody);
  curl_easy_setopt(c, CURLOPT_WRITEDATA, &client->body);
  curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, onHeader);
  curl_easy_setopt(c, CURLOPT_HEADERDATA, &reply);
  CURLcode r = curl_easy_perform(c);
  long code = 0;
  curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
  curl_slist_free_all(h);
  curl_easy_cleanup(c);
  if (r != CURLE_OK) {
    Serial.printf("[sim] %s: %s\n", url.c_str(), curl_easy_strerror(r));
    client->stop();
    return -1;
  }
  size = (int)client->body.size();
  return (int)code;
}
