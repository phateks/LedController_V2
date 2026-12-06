#include "net.h"
#include <WiFi.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <esp_wifi.h>

namespace net {

static const char* AP_PASS = "ledcontroller";
static const uint32_t FALLBACK_AFTER_MS = 60000;   // no network -> open setup AP
static const uint32_t WIFI_RETRY_MS = 120000;      // STA retry while fallback AP is up

static NetCfg cfg_;
static std::string host_;
static bool setup_ = false;
static volatile bool gotIp_ = false;
static volatile uint32_t gotIpAt_ = 0, lostAt_ = 0;
static bool ap_ = false;
static bool mdns_ = false;
static uint32_t lastStaRetry_ = 0;
static DNSServer dns_;
static String apSsid_;

static void startAP() {
  if (ap_) return;
  WiFi.softAPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0));
  WiFi.softAP(apSsid_.c_str(), AP_PASS);
  dns_.start(53, "*", IPAddress(192, 168, 4, 1));
  ap_ = true;
  Serial.printf("[net] setup AP '%s' started (pass '%s') -> http://192.168.4.1\n", apSsid_.c_str(), AP_PASS);
}

static void stopAP() {
  if (!ap_) return;
  dns_.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  ap_ = false;
  Serial.println("[net] setup AP stopped");
}

static void onEvent(arduino_event_id_t ev, arduino_event_info_t) {
  switch (ev) {
    case ARDUINO_EVENT_WIFI_STA_CONNECTED:
      // Like ESPHome power_save_mode: NONE + output_power: 20dB. Re-applied on every (re)connect:
      // with modem sleep the AP holds packets for us until we wake -> HA commands 1-3 s late on a weak link.
      esp_wifi_set_ps(WIFI_PS_NONE);
      esp_wifi_set_max_tx_power(80);  // 0.25 dBm units -> 20 dBm (clamped to what the chip allows)
      break;
    case ARDUINO_EVENT_WIFI_STA_GOT_IP:
      gotIp_ = true;
      gotIpAt_ = millis();
      break;
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
    case ARDUINO_EVENT_WIFI_STA_LOST_IP:
      if (gotIp_) lostAt_ = millis();
      gotIp_ = false;
      break;
    default:
      break;
  }
}

static bool parseIp(const std::string& s, IPAddress& ip) { return !s.empty() && ip.fromString(s.c_str()); }

void begin(const NetCfg& c, const SysCfg& s, bool setup) {
  cfg_ = c;
  host_ = s.host;
  setup_ = setup || !c.configured();
  uint8_t m[6];
  WiFi.macAddress(m);
  char buf[32];
  snprintf(buf, sizeof buf, "LedController-%02X%02X", m[4], m[5]);
  apSsid_ = buf;
  WiFi.onEvent(onEvent);
  lostAt_ = millis();

  if (setup_) {
    WiFi.mode(WIFI_AP_STA);  // STA part only for scanning networks
    WiFi.setSleep(false);
    startAP();
    return;
  }

  IPAddress ip, gw, mask, dns;
  bool st = !c.dhcp && parseIp(c.ip, ip) && parseIp(c.gw, gw) && parseIp(c.mask, mask);
  if (st && !parseIp(c.dns, dns)) dns = gw;

  WiFi.mode(WIFI_STA);
  WiFi.setHostname(host_.c_str());
  if (st) WiFi.config(ip, gw, mask, dns);
  WiFi.setAutoReconnect(true);
  WiFi.begin(c.ssid.c_str(), c.pass.c_str());
  WiFi.setSleep(false);  // no modem sleep: commands from HA arrive without the beacon delay
  esp_wifi_set_ps(WIFI_PS_NONE);
  esp_wifi_set_max_tx_power(80);  // 20 dBm, as the old ESPHome config of this board
  Serial.printf("[net] WiFi connecting to '%s'\n", c.ssid.c_str());
}

void loop(uint32_t now) {
  if (ap_) dns_.processNextRequest();
  if (setup_) return;

  if (gotIp_ && !mdns_) {
    mdns_ = MDNS.begin(host_.c_str());
    if (mdns_) MDNS.addService("http", "tcp", 80);
    Serial.printf("[net] online, IP %s (http://%s.local)\n", ip().c_str(), host_.c_str());
  }

  if (!gotIp_ && !ap_ && now - lostAt_ > FALLBACK_AFTER_MS) {
    Serial.println("[net] no network for 60 s -> fallback setup AP");
    WiFi.setAutoReconnect(false);  // STA reconnect scans disturb the AP; retry manually
    WiFi.mode(WIFI_AP_STA);
    lastStaRetry_ = now;
    startAP();
  }

  if (ap_ && !gotIp_ && WiFi.softAPgetStationNum() == 0 && now - lastStaRetry_ > WIFI_RETRY_MS) {
    lastStaRetry_ = now;
    WiFi.begin(cfg_.ssid.c_str(), cfg_.pass.c_str());
  }

  if (ap_ && gotIp_ && WiFi.softAPgetStationNum() == 0 && now - gotIpAt_ > 30000) {
    stopAP();
    WiFi.setAutoReconnect(true);
  }
}

bool connected() { return gotIp_; }
bool setupMode() { return setup_; }
bool apActive() { return ap_; }
String apSsid() { return apSsid_; }

String ip() {
  if (!gotIp_) return ap_ ? String("192.168.4.1") : String("");
  return WiFi.localIP().toString();
}

const char* modeName() { return setup_ ? "setup" : "wifi"; }
int rssi() { return gotIp_ ? WiFi.RSSI() : 0; }

int txPowerQdbm() {
  int8_t p = 0;
  return esp_wifi_get_max_tx_power(&p) == ESP_OK ? p : -1;
}

bool powerSave() {
  wifi_ps_type_t t = WIFI_PS_NONE;
  return esp_wifi_get_ps(&t) == ESP_OK && t != WIFI_PS_NONE;
}
String mac() { return WiFi.macAddress(); }

void startScan() {
  if (WiFi.scanComplete() == WIFI_SCAN_RUNNING) return;
  if (WiFi.getMode() == WIFI_OFF) WiFi.mode(WIFI_STA);
  else if (WiFi.getMode() == WIFI_AP) WiFi.mode(WIFI_AP_STA);
  WiFi.scanDelete();
  WiFi.scanNetworks(true);
}

int scanResults(JsonArray out) {
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return -1;
  if (n < 0) { startScan(); return -1; }
  for (int i = 0; i < n; ++i) {
    String ssid = WiFi.SSID(i);
    if (ssid.isEmpty()) continue;
    bool dup = false;
    for (JsonObject o : out)
      if (ssid == o["ssid"].as<const char*>()) { dup = true; break; }
    if (dup) continue;
    JsonObject o = out.add<JsonObject>();
    o["ssid"] = ssid;
    o["rssi"] = WiFi.RSSI(i);
    o["lock"] = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
  }
  return n;
}

}  // namespace net
