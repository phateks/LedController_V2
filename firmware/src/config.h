// User configuration (stored as /config.json on LittleFS).
#pragma once
#include <string>
#include <vector>
#include <ArduinoJson.h>
#include "logic.h"

struct NetCfg {
  std::string ssid, pass;
  bool dhcp = true;
  std::string ip, gw, mask, dns;
  bool configured() const { return !ssid.empty(); }
};

struct MqttCfg {
  bool enabled = false;
  std::string host;
  uint16_t port = 1883;
  std::string user, pass;
  std::string base = "ledcontroller";    // topic prefix
  std::string disc = "homeassistant";    // HA discovery prefix
};

// Language of everything the user reads: web UI, validation errors, Home Assistant entity names
enum Lang : uint8_t { LANG_EN = 0, LANG_RO = 1 };
extern uint8_t g_lang;  // current language (set from sys.lang)
inline const char* T(const char* ro, const char* en) { return g_lang == LANG_RO ? ro : en; }

struct SysCfg {
  uint8_t lang = LANG_EN;
  std::string name = "LED Controller";
  std::string host = "ledcontroller";    // mDNS host name -> ledcontroller.local
  std::string admin;                     // no longer used (the web UI has no password); always empty
  uint16_t pwmFreq = 1000;               // MOSFET PWM frequency (Hz)
  bool statusLed = true;                 // status LED (LED2) on/off; off = never lit except the BOOT-hold feedback
  bool txLed = true;                     // LED3 sits on TXD0 (lit while the line idles high); false = serial log off, LED3 dark
};

// Addressable LED chip families (timing + colour channels)
enum Chip : uint8_t { CHIP_WS2812 = 0, CHIP_WS2811 = 1, CHIP_WS2811_400 = 2, CHIP_SK6812 = 3 };
inline bool chipRgbw(Chip c) { return c == CHIP_SK6812; }
// What kind of LEDs the digital strip has: colour (RGB / RGBW, by chip) or warm + cold white (CCT)
enum StripType : uint8_t { STRIP_RGB = 0, STRIP_CCT = 1 };

struct OutCfg {
  uint8_t sel = SEL_BOTH;        // which outputs are used (OutSel)
  uint16_t leds = 60;            // digital strip: number of pixels (WS2811 12 V: 1 pixel = 3 LEDs)
  Chip chip = CHIP_WS2811;
  std::string order = "GRB";     // byte order on the wire (RGB permutation, + W for RGBW chips;
                                 // CCT: permutation of W = warm, C = cold, X = unused channel)
  uint8_t type = STRIP_RGB;
  uint16_t warmK = 2700;         // CCT: colour temperature of the warm and the cold LEDs
  uint16_t coldK = 6500;
};
inline bool outRgbw(const OutCfg& o) { return o.type == STRIP_RGB && chipRgbw(o.chip); }
constexpr uint16_t MAX_LEDS = 1000;    // 1000 x 30 us = 30 ms per frame, 3-4 kB RAM
// Lights on the board in total (digital strip segments included); bit 31 of the change mask is the outputs
constexpr size_t MAX_DEVS = 30;

struct Config {
  NetCfg net;
  MqttCfg mqtt;
  SysCfg sys;
  OutCfg out;
  std::vector<DevCfg> devs;
};

// Factory default for an output selection:
//   MOS -> dimmer "LED clasic", PIX -> RGB strip "LED digital", both driven by IN1 (up) / IN2 (down)
std::vector<DevCfg> defaultDevices(uint8_t sel = SEL_BOTH);

const char* chipName(Chip c);
bool parseChip(const std::string& s, Chip& c);

// Parse + validate. Secrets missing from the JSON are taken from `old`.
// Returns false and fills err (Romanian, user-facing) on validation failure.
bool configFromJson(JsonVariantConst j, const Config& old, Config& out, std::string& err);
// redact = true replaces passwords with "" and adds "...Set": true flags.
void configToJson(const Config& c, JsonObject j, bool redact);
