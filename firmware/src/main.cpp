// LED Controller V2 firmware - ESP32-C3-MINI-1 (KiCad project led_controller)
// Two outputs, selectable in the web UI: MOSFET PWM (classic strip) and/or a digital
// (addressable) strip. Same architecture and web UI as House Master / LED Dimmer.
//
// Tasks:
//   io task (10 ms):  read buttons, run local logic, write PWM + strip. Works with no network.
//   Arduino loop:     network, MQTT, web live updates, state saving, status LED.
//   async_tcp task:   web server / websocket handlers.
#include <Arduino.h>
#include <LittleFS.h>
#include "app.h"
#include "hal.h"
#include "net.h"
#include "mqtt.h"
#include "web.h"

namespace app {

Config cfg;
Engine engine;
SemaphoreHandle_t mx;
QueueHandle_t cmdQ;
volatile uint32_t devDirty = 0;
volatile bool inDirty = false;
volatile bool cfgSaveReq = false;
volatile uint32_t cfgGen = 1;
volatile bool rebootAt = false;
uint32_t rebootTime = 0;
static float rawDuty[N_OUT];  // test values for outputs not used by any device

float outputDuty(uint8_t o) {
  if (o >= N_OUT) return 0;
  return engine.deviceForOutput(o) >= 0 ? engine.outDuty(o) : rawDuty[o];
}

void sendCmd(const Cmd& c) { xQueueSend(cmdQ, &c, 0); }

void requestReboot(uint32_t delayMs) {
  rebootTime = millis() + delayMs;
  rebootAt = true;
}

std::string uid() {
  uint64_t m = ESP.getEfuseMac();
  char b[16];
  snprintf(b, sizeof b, "lc_%02x%02x%02x", (uint8_t)(m >> 24), (uint8_t)(m >> 32), (uint8_t)(m >> 40));
  return b;
}

static bool netEqual(const NetCfg& a, const NetCfg& b) {
  return a.ssid == b.ssid && a.pass == b.pass && a.dhcp == b.dhcp && a.ip == b.ip && a.gw == b.gw &&
         a.mask == b.mask && a.dns == b.dns;
}

bool applyConfigJson(JsonVariantConst j, std::string& err, bool& needReboot) {
  Config old;
  {
    Lock l;
    old = cfg;
  }
  Config n;
  if (!configFromJson(j, old, n, err)) return false;
  needReboot = !netEqual(old.net, n.net) || old.sys.host != n.sys.host || old.sys.admin != n.sys.admin ||
               (net::setupMode() && n.net.configured());
  if (!saveConfig(n)) {
    err = T("Nu pot salva configurația în flash", "Cannot save the configuration to flash");
    return false;
  }
  {
    Lock l;
    cfg = n;
    g_lang = n.sys.lang;
    for (int o = 0; o < N_OUT; ++o) rawDuty[o] = 0;
    if (old.out.sel != n.out.sel || old.out.leds != n.out.leds || old.out.chip != n.out.chip ||
        old.out.order != n.out.order)
      hal::configureOutputs(n.out);
    hal::setPwmFrequency(n.sys.pwmFreq);
    engine.configure(n.devs);
    devDirty = 0xFFFFFFFF;
  }
  cfgGen = cfgGen + 1;
  Serial.printf("[cfg] applied: %u devices%s\n", (unsigned)n.devs.size(),
                needReboot ? " (network change -> reboot needed)" : "");
  return true;
}

}  // namespace app

// ---------------------------------------------------------------- I/O task
static void onOut(uint8_t out, float duty, const Color& c, const PixOut& p, void*) { hal::setOutput(out, duty, c, p); }
static void onChange(int d, void*) {
  if (d >= 0 && d < 31) app::devDirty |= (1u << d);
}

static void ioTask(void*) {
  static bool last[N_IN];
  TickType_t wake = xTaskGetTickCount();
  for (;;) {
    uint32_t now = millis();
    {
      app::Lock l;
      hal::poll(now);
      Cmd c;
      while (xQueueReceive(app::cmdQ, &c, 0) == pdTRUE) {
        if (c.kind == Cmd::DEV) {
          if (c.hasSeq && c.dev >= 0 && c.dev < app::engine.count() && c.dev < (int)app::cfg.devs.size() &&
              app::cfg.devs[c.dev].id == app::engine.cfg(c.dev).id && app::cfg.devs[c.dev].seq != c.seq) {
            app::engine.setSeq(c.dev, c.seq);  // first: an "on" in the same command already uses it
            app::cfg.devs[c.dev].seq = app::engine.cfg(c.dev).seq;
            app::cfgSaveReq = true;
          }
          app::engine.command(c.dev, c.on, c.level, c.hasColor ? &c.color : nullptr, c.hasMired ? (int)c.mired : -1);
        } else if (c.out < N_OUT && app::engine.deviceForOutput(c.out) < 0 &&
                   outputEnabled(c.out, app::cfg.out.sel)) {
          app::rawDuty[c.out] = constrain(c.duty, 0.0f, 1.0f);
          hal::setOutput(c.out, app::rawDuty[c.out], Color());
          app::devDirty |= 0x80000000u;
        }
      }
      const bool* in = hal::inputs();
      app::engine.onInputs(in, now);
      app::engine.tick(now);
      hal::flush(now);
      // The output indicator in the web UI follows fades too (at most ~10 updates/s)
      static float sentDuty[N_OUT];
      static uint32_t lastOutPush = 0;
      if (now - lastOutPush >= 100) {
        bool diff = false;
        for (uint8_t o = 0; o < N_OUT; ++o) {
          float d = app::outputDuty(o);
          if (fabsf(d - sentDuty[o]) > 0.001f) { sentDuty[o] = d; diff = true; }
        }
        if (diff) { app::devDirty |= 0x80000000u; lastOutPush = now; }
      }
      if (memcmp(last, in, sizeof last) != 0) {
        memcpy(last, in, sizeof last);
        app::inDirty = true;
      }
    }
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(10));
  }
}

// ---------------------------------------------------------------- setup button
// Hold the BOOT button (GPIO9) for 10 s while running -> restart into the setup AP.
static const int SETUP_BTN = 9;
static uint32_t btnSince = 0;

static void checkSetupButton(uint32_t now) {
  if (digitalRead(SETUP_BTN) == LOW) {
    if (!btnSince) btnSince = now ? now : 1;
    else if (now - btnSince > 10000) {
      Serial.println("[sys] setup button held -> setup AP after reboot");
      app::setSetupFlag();
      btnSince = 0;
      app::requestReboot(200);
    }
  } else {
    btnSince = 0;
  }
}

// ---------------------------------------------------------------- status LED
//   setup AP        : slow blink (1 s)
//   no network      : fast blink (250 ms)
//   online, no MQTT : short flash every 2 s (only when MQTT is enabled)
//   all good        : steady on
//   BOOT held       : off, then fast flicker after 10 s (shown even with the LED switched off)
// Sistem tab: status LED on / off
// LED3 is wired to TXD0 (GPIO21): lit whenever the UART line idles high.
// Turning it off = stop the serial log and hold the pin low.
static void txLed(bool want) {
  static int8_t cur = 1;  // Serial is started in setup()
  if ((int8_t)want == cur) return;
  cur = want;
  if (want) {
    Serial.begin(115200);
    Serial.println("[sys] serial log on");
  } else {
    Serial.println("[sys] serial log off (LED3 dark)");
    Serial.flush();
    Serial.end();
    pinMode(21, OUTPUT);
    digitalWrite(21, LOW);
  }
}

static void statusLed(uint32_t now) {
  bool en, mq, tx;
  {
    app::Lock l;
    en = app::cfg.sys.statusLed;
    mq = app::cfg.mqtt.enabled;
    tx = app::cfg.sys.txLed;
  }
  txLed(tx);

  bool on;
  if (btnSince) on = (now - btnSince > 10000) ? ((now / 60) & 1) : false;
  else if (!en) on = false;
  else if (net::setupMode() || net::apActive()) on = (now / 500) & 1;
  else if (!net::connected()) on = (now / 125) & 1;
  else if (mq && !mqtt::connected()) on = (now % 2000) < 120;
  else on = true;
  hal::statusLed(on);
}

// ---------------------------------------------------------------- Arduino
void setup() {
  Serial.begin(115200);
  delay(50);
  Serial.printf("\n[sys] LED Controller %s\n", FW_VERSION);
  pinMode(SETUP_BTN, INPUT_PULLUP);

  app::mx = xSemaphoreCreateMutex();
  app::cmdQ = xQueueCreate(32, sizeof(Cmd));

  if (!LittleFS.begin(true)) Serial.println("[sys] LittleFS mount failed");
  if (!app::loadConfig(app::cfg)) {
    Serial.println("[cfg] no config, using defaults (MOS dimmer + digital strip, IN1 up / IN2 down)");
    app::cfg.devs = defaultDevices(app::cfg.out.sel);
  }
  g_lang = app::cfg.sys.lang;

  hal::begin(app::cfg.sys.pwmFreq, app::cfg.out);
  app::engine.setCallbacks(onOut, onChange, nullptr);
  app::engine.configure(app::cfg.devs);
  app::restoreStates();
  hal::flush(millis());
  const OutCfg& oc = app::cfg.out;
  Serial.printf("[hw] MOS %s", (oc.sel & SEL_MOS) ? "on" : "off");
  if (oc.sel & SEL_MOS) Serial.printf(" (PWM %u Hz, %u bit)", hal::pwmFrequency(), hal::pwmBits());
  Serial.printf(" | PIX %s\n", (oc.sel & SEL_PIX) ? (hal::pixOk() ? "on" : "EROARE") : "off");

  // ESP32-C3 is single core: plain task, higher priority than the Arduino loop
  xTaskCreate(ioTask, "io", 6144, nullptr, 5, nullptr);

  bool forceSetup = app::forceSetupFlag(true);
  net::begin(app::cfg.net, app::cfg.sys, forceSetup);
  mqtt::begin();
  web::begin();
}

void loop() {
  static uint32_t statesDirtyAt = 0;
  uint32_t now = millis();

  net::loop(now);
  mqtt::loop(now);

  uint32_t changed;
  {
    app::Lock l;
    changed = app::devDirty;
    app::devDirty = 0;
  }
  uint32_t devMask = changed & 0x7FFFFFFFu;
  if (devMask) {
    for (int i = 0; i < 31; ++i)
      if (devMask & (1u << i)) mqtt::publishDevice(i);
    statesDirtyAt = now ? now : 1;
  }
  web::loop(now, changed);

  // Effect chosen in Home Assistant: persist it like a change from the web UI
  if (app::cfgSaveReq) {
    app::cfgSaveReq = false;
    Config copy;
    {
      app::Lock l;
      copy = app::cfg;
    }
    Serial.printf("[cfg] saved after a change from HA: %s\n", app::saveConfig(copy) ? "ok" : "FAILED");
    web::configChanged();
  }

  if (statesDirtyAt && now - statesDirtyAt > 3000) {
    statesDirtyAt = 0;
    app::saveStates();
  }

  checkSetupButton(now);
  statusLed(now);

  if (app::rebootAt && (int32_t)(now - app::rebootTime) >= 0) {
    app::saveStates();
    Serial.println("[sys] reboot");
    delay(100);
    ESP.restart();
  }
  delay(2);
}
