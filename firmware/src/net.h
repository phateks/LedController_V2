#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include "config.h"

namespace net {

// setup = true: start only the configuration access point
void begin(const NetCfg& c, const SysCfg& s, bool setup);
void loop(uint32_t now);
bool connected();
bool setupMode();
bool apActive();
String ip();
String apSsid();
const char* modeName();   // "wifi" / "setup"
int rssi();
int txPowerQdbm();   // WiFi TX power limit in 0.25 dBm units (-1 unknown)
bool powerSave();    // modem sleep active (should be false)
String mac();
// WiFi scan: returns -1 while running, else number of networks written to out
void startScan();
int scanResults(JsonArray out);

}  // namespace net
