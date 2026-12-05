// PC unit tests for the hardware-independent parts (logic + config validation).
// Build: g++ -std=c++17 -I src -I <ArduinoJson>/src test/host/test_main.cpp src/logic.cpp src/hw_map.cpp src/config_json.cpp -o lctest
#include <cstdio>
#include <cstring>
#include <cmath>
#include "logic.h"
#include "config.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)

static float outs[N_OUT];
static Color cols[N_OUT];
static int changes = 0;
static void onOut(uint8_t o, float d, const Color& c, void*) { outs[o] = d; cols[o] = c; }
static void onCh(int, void*) { ++changes; }

struct Sim {
  Engine e;
  bool in[N_IN] = {};
  uint32_t t = 1000;
  Sim(const std::vector<DevCfg>& d) {
    e.setCallbacks(onOut, onCh, nullptr);
    memset(outs, 0, sizeof outs);
    e.configure(d);
    e.onInputs(in, t);
  }
  void step(uint32_t ms) {
    for (uint32_t k = 0; k < ms; k += 10) { t += 10; e.onInputs(in, t); e.tick(t); }
  }
  void press(uint8_t x, uint32_t ms) { in[x] = true; step(ms); in[x] = false; step(20); }
};

static uint8_t I(const char* s) { return parseInput(s); }
static uint8_t O(const char* s) { return parseOutput(s); }
static bool near(float a, float b) { return fabsf(a - b) < 0.002f; }

static bool parse(const char* json, Config& c, std::string& err, const Config& def = Config()) {
  JsonDocument j;
  deserializeJson(j, json);
  return configFromJson(j.as<JsonVariantConst>(), def, c, err);
}

int main() {
  // ---- hw map
  CHECK(I("IN1") == 0 && I("in2") == 1 && I("IN3") == IN_NONE && I("IN0") == IN_NONE);
  CHECK(O("MOS") == OUT_MOS && O("pix") == OUT_PIX && O("CH1") == OUT_NONE && O("MOS1") == OUT_NONE);
  char b[8];
  CHECK(!strcmp(inputName(1, b, 8), "IN2") && !strcmp(outputName(OUT_PIX, b, 8), "PIX"));
  CHECK(outputEnabled(OUT_MOS, SEL_MOS) && !outputEnabled(OUT_PIX, SEL_MOS) && outputEnabled(OUT_PIX, SEL_BOTH));

  // ---- factory defaults per selection
  {
    auto d = defaultDevices(SEL_BOTH);
    CHECK(d.size() == 2);
    CHECK(d[0].out == OUT_MOS && d[0].type == DT_DIMMER && d[0].inA[0] == I("IN1") && d[0].inB[0] == I("IN2"));
    CHECK(d[1].out == OUT_PIX && d[1].type == DT_RGB && d[1].inA[0] == I("IN1") && d[1].maxPct == 80);
    CHECK(defaultDevices(SEL_MOS).size() == 1 && defaultDevices(SEL_PIX)[0].out == OUT_PIX);
  }

  // ---- two-button dimmer on the MOSFET: short press toggles, long press ramps, down never switches off
  {
    DevCfg d; d.fadeMs = 0; d.id = "m"; d.type = DT_DIMMER; d.out = OUT_MOS; d.inA = {0}; d.inB = {1}; d.gamma = 1.0f;
    Sim s({d});
    s.press(0, 100);
    CHECK(near(outs[OUT_MOS], 1.0f));
    s.press(1, 1500);                     // ~11 steps of 5 % down
    CHECK(outs[OUT_MOS] > 0.3f && outs[OUT_MOS] < 0.6f);
    s.press(1, 5000);
    CHECK(s.e.state(0).on && near(s.e.state(0).level, 0.05f));
    s.press(0, 100);                      // short press = off
    CHECK(outs[OUT_MOS] == 0 && !s.e.state(0).on);
    s.press(0, 100);                      // back on at the remembered level
    CHECK(near(s.e.state(0).level, 0.05f) && outs[OUT_MOS] > 0);
  }

  // ---- "both": the same two buttons drive the MOSFET dimmer AND the digital strip together
  {
    auto d = defaultDevices(SEL_BOTH);
    for (auto& x : d) x.fadeMs = 0;
    Sim s(d);
    s.press(0, 100);
    CHECK(s.e.state(0).on && s.e.state(1).on);
    CHECK(outs[OUT_MOS] > 0.99f && near(outs[OUT_PIX], 0.80f));  // strip capped at max 80 %
    s.press(1, 1000);
    CHECK(s.e.state(0).level < 0.8f && near(s.e.state(0).level, s.e.state(1).level));
    s.press(1, 100);
    CHECK(!s.e.state(0).on && !s.e.state(1).on && outs[OUT_PIX] == 0);
  }

  // ---- RGB strip: colour from HA / web, brightness via gamma, colour kept while off
  {
    DevCfg d; d.fadeMs = 0; d.id = "p"; d.type = DT_RGB; d.out = OUT_PIX; d.inA = {0}; d.inB = {1}; d.gamma = 2.0f;
    Sim s({d});
    Color red; red.r = 255; red.g = 0; red.b = 0;
    s.e.command(0, -1, -1, &red);         // picking a colour switches on
    CHECK(s.e.state(0).on && cols[OUT_PIX] == red && near(outs[OUT_PIX], 1.0f));
    s.e.command(0, -1, 0.5f);
    CHECK(near(outs[OUT_PIX], 0.25f) && cols[OUT_PIX] == red);
    s.e.command(0, 0, -1);
    CHECK(outs[OUT_PIX] == 0 && s.e.state(0).color == red);
    s.press(0, 100);                      // button back on: same colour and level
    CHECK(s.e.state(0).on && cols[OUT_PIX] == red && near(outs[OUT_PIX], 0.25f));
    Color blue; blue.r = 0; blue.g = 0; blue.b = 255;
    s.e.command(0, 0, -1, &blue);         // colour while switching off: stored, stays off
    CHECK(!s.e.state(0).on && s.e.state(0).color == blue);
  }

  // ---- soft start / stop (fade): output follows the state at 100 % per fadeMs, state changes at once
  {
    DevCfg d; d.id = "f"; d.type = DT_DIMMER; d.out = OUT_MOS; d.inA = {0}; d.inB = {1}; d.gamma = 1.0f; d.fadeMs = 1000;
    Sim s({d});
    s.press(0, 100);                      // on (at release): state on at 100 % right away, output just started
    CHECK(s.e.state(0).on && outs[OUT_MOS] > 0.0f && outs[OUT_MOS] < 0.1f);
    s.step(1000);
    CHECK(near(outs[OUT_MOS], 1.0f));
    s.e.command(0, -1, 0.5f);             // 100 -> 50 % takes ~500 ms
    s.step(250);
    CHECK(outs[OUT_MOS] > 0.7f && outs[OUT_MOS] < 0.8f);
    s.step(300);
    CHECK(near(outs[OUT_MOS], 0.5f));
    s.e.command(0, 0, -1);                // soft stop
    CHECK(!s.e.state(0).on && outs[OUT_MOS] > 0.45f);
    s.step(600);
    CHECK(outs[OUT_MOS] == 0);
    // RGB colour cross-fade
    DevCfg p; p.id = "p"; p.type = DT_RGB; p.out = OUT_PIX; p.gamma = 1.0f; p.fadeMs = 1000;
    Sim q({p});
    Color red; red.r = 255; red.g = 0; red.b = 0;
    q.e.command(0, 1, 1.0f, &red);
    q.step(1100);
    CHECK(cols[OUT_PIX] == red && near(outs[OUT_PIX], 1.0f));
    Color blue; blue.r = 0; blue.g = 0; blue.b = 255;
    q.e.command(0, -1, -1, &blue);
    q.step(500);
    CHECK(cols[OUT_PIX].r > 100 && cols[OUT_PIX].r < 155 && cols[OUT_PIX].b > 100 && cols[OUT_PIX].b < 155);
    q.step(600);
    CHECK(cols[OUT_PIX] == blue);
  }

  // ---- switch on the MOSFET
  {
    DevCfg d; d.fadeMs = 0; d.id = "sw"; d.type = DT_SWITCH; d.out = OUT_MOS; d.inA = {0, 1}; d.mode = SW_PUSH;
    Sim s({d});
    s.press(0, 100);
    CHECK(outs[OUT_MOS] == 1);
    s.press(1, 100);
    CHECK(outs[OUT_MOS] == 0);
  }

  // ---- config validation
  {
    Config c;
    std::string err;
    // same output twice
    CHECK(!parse(R"({"devices":[{"id":"a","out":"MOS"},{"id":"b","out":"MOS"}]})", c, err) && err.find("MOS") != std::string::npos);
    // rgb only on PIX, PIX only rgb
    CHECK(!parse(R"({"devices":[{"id":"a","type":"rgb","out":"MOS"}]})", c, err));
    CHECK(!parse(R"({"devices":[{"id":"a","type":"dimmer","out":"PIX"}]})", c, err));
    CHECK(parse(R"({"devices":[{"id":"a","out":"PIX","in":["IN1"]}]})", c, err) && c.devs[0].type == DT_RGB);
    // output switched off but still used
    CHECK(!parse(R"({"outputs":{"use":"mos"},"devices":[{"id":"a","out":"PIX"}]})", c, err) && err.find("dezactivat") != std::string::npos);
    {
      Config old;
      old.devs = defaultDevices(SEL_BOTH);
      CHECK(!parse(R"({"outputs":{"use":"pix"}})", c, err, old));  // device list not sent: MOS dimmer left behind
      CHECK(parse(R"({"outputs":{"use":"pix"},"devices":[{"id":"led_digital","out":"PIX","in":["IN1"],"in2":["IN2"]}]})", c, err, old));
      CHECK(c.out.sel == SEL_PIX && c.devs.size() == 1);
    }
    // strip settings
    CHECK(parse(R"({"outputs":{"leds":5000,"chip":"ws2812","order":"rgb"}})", c, err) && c.out.leds == MAX_LEDS && c.out.order == "RGB" && c.out.chip == CHIP_WS2812);
    CHECK(parse(R"({"outputs":{"chip":"sk6812","order":"GRB"}})", c, err) && c.out.order == "GRBW");  // RGB -> RGBW chip
    CHECK(!parse(R"({"outputs":{"order":"GGB"}})", c, err));
    CHECK(!parse(R"({"outputs":{"chip":"apa102"}})", c, err));
    CHECK(!parse(R"({"outputs":{"use":"none"}})", c, err));
    // inputs
    CHECK(!parse(R"({"devices":[{"id":"a","out":"MOS","in":["IN3"]}]})", c, err));
    CHECK(!parse(R"({"devices":[{"id":"a","out":"MOS","in":["IN1"],"in2":["IN1"]}]})", c, err));
    CHECK(parse(R"({"sys":{"pwmFreq":50000},"net":{"ssid":"x","pass":"p"}})", c, err) && c.sys.pwmFreq == 20000 && c.net.ssid == "x");
    CHECK(c.sys.statusLed && c.sys.txLed);
    CHECK(parse(R"({"sys":{"txLed":false}})", c, err) && !c.sys.txLed);
    CHECK(parse(R"({"sys":{"led":false}})", c, err) && !c.sys.statusLed);
    CHECK(parse(R"({"devices":[{"id":"a","out":"MOS","fade":99999}]})", c, err) && c.devs[0].fadeMs == 10000);
    CHECK(parse(R"({"devices":[{"id":"a","out":"MOS"}]})", c, err) && c.devs[0].fadeMs == 1000);

    // round trip, passwords redacted but kept from the old config
    Config def;
    def.devs = defaultDevices(SEL_BOTH);
    def.out.chip = CHIP_SK6812;
    def.out.order = "GRBW";
    def.mqtt.pass = "secret";
    JsonDocument out;
    configToJson(def, out.to<JsonObject>(), true);
    CHECK(out["mqtt"]["pass"] == "" && out["mqtt"]["passSet"] == true);
    CHECK(out["outputs"]["use"] == "both" && out["outputs"]["chip"] == "sk6812" && out["devices"][1]["type"] == "rgb");
    out["mqtt"].remove("pass");
    Config back;
    CHECK(configFromJson(out.as<JsonVariantConst>(), def, back, err));
    CHECK(back.mqtt.pass == "secret" && back.devs.size() == 2 && back.devs[1].type == DT_RGB && back.out.order == "GRBW");
  }

  printf(fails ? "%d FAILED\n" : "all tests passed\n", fails);
  return fails ? 1 : 0;
}
