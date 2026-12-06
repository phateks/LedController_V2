// Shared application state between the I/O task, the network loop and the web server.
#pragma once
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/queue.h>
#include "config.h"
#include "logic.h"

#define FW_VERSION "1.5.0-local"  // local builds only; the release workflow sets the version from the fw-v* tag

// Command sent to the I/O task (from MQTT or the web UI)
struct Cmd {
  enum Kind : uint8_t { DEV = 0, RAW_OUT = 1 } kind;
  int16_t dev;    // device index (DEV)
  int8_t on;      // -1 keep, 0 off, 1 on
  float level;    // <0 keep, 0..1
  bool hasColor;  // DEV on an RGB strip: color is valid
  Color color;
  bool hasMired;  // DEV on a CCT strip: mired is valid
  uint16_t mired;
  bool hasSeq;    // DEV on a strip: change the sequential effect (saved in the config)
  uint8_t seq;
  uint8_t out;    // RAW_OUT: output linear index (only for unbound outputs)
  float duty;     // RAW_OUT (PIX: white at this brightness)
};

namespace app {

extern Config cfg;                 // guarded by mx
extern Engine engine;              // guarded by mx
extern SemaphoreHandle_t mx;
extern QueueHandle_t cmdQ;

// Bits set by the I/O task, consumed by the main loop
extern volatile uint32_t devDirty;   // bit i = device i changed
extern volatile bool inDirty;        // some input changed
extern volatile bool cfgSaveReq;     // config changed outside the web UI (effect from HA): save + tell the UI
extern volatile uint32_t cfgGen;     // incremented on every config apply
extern volatile bool rebootAt;       // reboot requested
extern uint32_t rebootTime;

struct Lock {
  Lock() { xSemaphoreTake(mx, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(mx); }
};

// Validate + store + apply. Returns false with err on validation failure.
// needReboot is set when network settings changed.
bool applyConfigJson(JsonVariantConst j, std::string& err, bool& needReboot);
void sendCmd(const Cmd& c);
float outputDuty(uint8_t out);      // current duty of an output (call under Lock)
void requestReboot(uint32_t delayMs = 800);
std::string uid();                 // "lc_a1b2c3" (from MAC)

// storage.cpp
bool loadConfig(Config& c);
bool saveConfig(const Config& c);
void factoryReset();
void saveStates();                 // device on/level -> NVS (call from main loop, debounced)
void restoreStates();              // NVS -> engine (call once after configure)
bool forceSetupFlag(bool clear);   // one-shot "start in setup AP" flag
void setSetupFlag();

}  // namespace app
