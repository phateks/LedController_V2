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
static PixOut seqs[N_OUT];
static float segD[40];          // digital strip: duty per light slot
static PixOut segP[40];
static int resets = 0;
static void onOut(uint8_t o, float d, const Color& c, const PixOut& p, void*) {
  if (o == OUT_PIX && p.slot == PixOut::RESET) { ++resets; return; }
  outs[o] = d; cols[o] = c; seqs[o] = p;
  if (o == OUT_PIX && p.slot < 40) { segD[p.slot] = d; segP[p.slot] = p; }
}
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
  g_lang = LANG_RO;  // the validation tests below look for Romanian words; English is checked separately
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

  // ---- sequential on / off (follow me) on the digital strip
  {
    DevCfg p; p.id = "s"; p.type = DT_RGB; p.out = OUT_PIX; p.inA = {0}; p.gamma = 1.0f; p.fadeMs = 1000;
    p.seq = SEQ_START; p.seqMs = 1000;
    Sim q({p});
    Color red; red.r = 255; red.g = 0; red.b = 0;
    q.e.command(0, 1, 0.8f, &red);         // on: full brightness + colour at once, strip fills
    CHECK(near(outs[OUT_PIX], 0.8f) && cols[OUT_PIX] == red && seqs[OUT_PIX].mode == SEQ_START && seqs[OUT_PIX].reveal < 0.05f);
    q.step(500);
    CHECK(seqs[OUT_PIX].reveal > 0.4f && seqs[OUT_PIX].reveal < 0.6f && near(outs[OUT_PIX], 0.8f));
    q.step(600);
    CHECK(near(seqs[OUT_PIX].reveal, 1.0f));
    q.e.command(0, -1, 0.4f);              // level change while on: normal fade, strip stays full
    q.step(500);
    CHECK(near(outs[OUT_PIX], 0.4f) && near(seqs[OUT_PIX].reveal, 1.0f));
    q.e.command(0, 0, -1);                 // off: strip empties at the same brightness, then dark
    q.step(500);
    CHECK(!q.e.state(0).on && near(outs[OUT_PIX], 0.4f) && seqs[OUT_PIX].reveal > 0.4f && seqs[OUT_PIX].reveal < 0.6f);
    q.step(600);
    CHECK(outs[OUT_PIX] == 0 && seqs[OUT_PIX].reveal <= 0.0f);
    q.press(0, 100);                       // button on: fills again with the remembered colour / level
    q.step(1100);
    CHECK(q.e.state(0).on && near(outs[OUT_PIX], 0.4f) && cols[OUT_PIX] == red && near(seqs[OUT_PIX].reveal, 1.0f));
    q.e.command(0, 0, -1);                 // off half-way, then on again: grows back from where it was
    q.step(300);
    float r1 = seqs[OUT_PIX].reveal;
    q.e.command(0, 1, -1);
    q.step(100);
    CHECK(r1 > 0.6f && r1 < 0.8f && seqs[OUT_PIX].reveal > r1);
    // effect changed at run time (from HA): applies from the next on / off, nothing blinks now
    DevCfg h; h.id = "h"; h.type = DT_RGB; h.out = OUT_PIX; h.gamma = 1.0f; h.fadeMs = 0; h.seqMs = 1000;
    Sim y({h});
    y.e.command(0, 1, 1.0f);
    CHECK(near(seqs[OUT_PIX].reveal, 1.0f) && outs[OUT_PIX] > 0.99f);
    y.e.setSeq(0, SEQ_END);                // on + effect switched on: stays full
    y.step(300);
    CHECK(y.e.cfg(0).seq == SEQ_END && near(seqs[OUT_PIX].reveal, 1.0f) && outs[OUT_PIX] > 0.99f);
    y.e.command(0, 0, -1);                 // next off uses it
    y.step(500);
    CHECK(seqs[OUT_PIX].mode == SEQ_END && seqs[OUT_PIX].reveal > 0.4f && seqs[OUT_PIX].reveal < 0.6f);
    y.step(600);
    CHECK(outs[OUT_PIX] == 0);
    y.e.setSeq(0, SEQ_CENTER);             // off + new effect, then on in the same command (HA: effect + ON)
    CHECK(outs[OUT_PIX] == 0);
    y.e.command(0, 1, -1);
    y.step(300);
    CHECK(seqs[OUT_PIX].mode == SEQ_CENTER && seqs[OUT_PIX].reveal > 0.2f && seqs[OUT_PIX].reveal < 0.4f);
    y.step(800);
    y.e.setSeq(0, SEQ_NONE);               // effect off while on: whole strip, no change
    CHECK(seqs[OUT_PIX].mode == SEQ_NONE && near(seqs[OUT_PIX].reveal, 1.0f) && outs[OUT_PIX] > 0.99f);
    y.e.command(0, 0, -1);
    CHECK(outs[OUT_PIX] == 0);             // no effect, no fade: off at once
    y.e.setSeq(0, 9);                      // invalid: ignored
    CHECK(y.e.cfg(0).seq == SEQ_NONE);

    // no effect: whole strip, reveal always 1
    DevCfg n; n.id = "n"; n.type = DT_RGB; n.out = OUT_PIX; n.fadeMs = 0;
    Sim z({n});
    z.e.command(0, 1, 1.0f);
    CHECK(seqs[OUT_PIX].mode == SEQ_NONE && near(seqs[OUT_PIX].reveal, 1.0f) && outs[OUT_PIX] > 0.99f);
  }

  // ---- CCT strip (warm + cold white): temperature -> channel levels, commands, fade / seq still work
  {
    DevCfg p; p.id = "c"; p.type = DT_RGB; p.out = OUT_PIX; p.gamma = 1.0f; p.fadeMs = 0;
    p.cct = true; p.mirCold = 154; p.mirWarm = 370;   // 6500 K .. 2700 K
    Color k = cctColor(p, 370);
    CHECK(k.w == 255 && k.r == 0);                      // fully warm
    k = cctColor(p, 154);
    CHECK(k.r == 255 && k.w == 0);                      // fully cold
    k = cctColor(p, 262);
    CHECK(k.r == 255 && k.w == 255);                    // middle: both LEDs on
    k = cctColor(p, 316);                               // 3/4 warm: warm full, cold 1/3
    CHECK(k.w == 255 && k.r > 75 && k.r < 95);
    CHECK(cctColor(p, 50).r == 255 && cctColor(p, 900).w == 255);  // clamped
    Sim q({p});
    q.e.command(0, -1, -1, nullptr, 370);               // picking a temperature switches on
    CHECK(q.e.state(0).on && q.e.state(0).mired == 370 && cols[OUT_PIX].w == 255 && cols[OUT_PIX].r == 0 && outs[OUT_PIX] > 0.99f);
    q.e.command(0, -1, -1, nullptr, 100);               // out of range -> coldest
    CHECK(q.e.state(0).mired == 154 && cols[OUT_PIX].r == 255 && cols[OUT_PIX].w == 0);
    Color red; red.r = 255; red.g = 0; red.b = 0; red.w = 0;
    q.e.command(0, -1, -1, &red);                       // RGB colour ignored on a CCT strip
    CHECK(cols[OUT_PIX].r == 255 && cols[OUT_PIX].w == 0 && q.e.state(0).mired == 154);
    // restore after power loss: colour channels follow the stored temperature
    DevState st; st.on = true; st.level = 0.5f; st.mired = 370;
    q.e.setState(0, st);
    CHECK(cols[OUT_PIX].w == 255 && cols[OUT_PIX].r == 0 && near(outs[OUT_PIX], 0.5f));
    // with fade: temperature changes cross-fade the two channels
    DevCfg f = p; f.fadeMs = 1000;
    Sim z({f});
    z.e.command(0, 1, 1.0f, nullptr, 154);
    z.step(1100);
    CHECK(cols[OUT_PIX].r == 255 && cols[OUT_PIX].w == 0);
    z.e.command(0, -1, -1, nullptr, 370);
    z.step(500);
    CHECK(cols[OUT_PIX].r > 100 && cols[OUT_PIX].r < 155 && cols[OUT_PIX].w > 100 && cols[OUT_PIX].w < 155);
    z.step(600);
    CHECK(cols[OUT_PIX].r == 0 && cols[OUT_PIX].w == 255);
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
    CHECK(parse(R"({"devices":[{"id":"a","out":"PIX","seq":"center","seqMs":20}]})", c, err) && c.devs[0].seq == SEQ_CENTER && c.devs[0].seqMs == 50);
    CHECK(parse(R"({"devices":[{"id":"a","out":"PIX"}]})", c, err) && c.devs[0].seq == SEQ_NONE && c.devs[0].seqMs == 700);
    CHECK(!parse(R"({"devices":[{"id":"a","out":"PIX","seq":"spiral"}]})", c, err));
    // CCT strip config
    CHECK(parse(R"({"outputs":{"type":"cct","order":"wcx","warmK":3000,"coldK":6000},"devices":[{"id":"a","out":"PIX"}]})", c, err));
    CHECK(c.out.type == STRIP_CCT && c.out.order == "WCX" && c.devs[0].cct && c.devs[0].mirWarm == 333 && c.devs[0].mirCold == 166);
    CHECK(!outRgbw(c.out));
    CHECK(!parse(R"({"outputs":{"type":"cct","order":"GRB"}})", c, err));                 // RGB order on a CCT strip
    CHECK(!parse(R"({"outputs":{"type":"cct","order":"WCX","chip":"sk6812"}})", c, err)); // RGBW chip
    CHECK(!parse(R"({"outputs":{"type":"cct","order":"WCX","warmK":4000,"coldK":4000}})", c, err));
    CHECK(!parse(R"({"outputs":{"type":"hsv"}})", c, err));
    CHECK(parse(R"({"outputs":{"type":"rgb","order":"GRB"},"devices":[{"id":"a","out":"PIX"}]})", c, err) && !c.devs[0].cct);
    {
      Config o2;                                         // only the outputs change: device on PIX follows
      o2.devs = defaultDevices(SEL_BOTH);
      CHECK(parse(R"({"outputs":{"type":"cct","order":"CWX"}})", c, err, o2) && c.devs[1].cct && !c.devs[0].cct);
      JsonDocument rt;
      configToJson(c, rt.to<JsonObject>(), false);
      CHECK(rt["outputs"]["type"] == "cct" && rt["outputs"]["order"] == "CWX" && rt["outputs"]["warmK"] == 2700);
    }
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

  // ---- language: errors and default names follow sys.lang; the setting round-trips
  {
    Config c, def;
    std::string err;
    g_lang = LANG_EN;
    CHECK(!parse(R"({"outputs":{"use":"mos"},"devices":[{"id":"a","out":"PIX"}]})", c, err) && err.find("disabled") != std::string::npos);
    CHECK(defaultDevices(SEL_BOTH)[0].name == "Classic LED");
    g_lang = LANG_RO;
    CHECK(!parse(R"({"outputs":{"use":"mos"},"devices":[{"id":"a","out":"PIX"}]})", c, err) && err.find("dezactivat") != std::string::npos);
    CHECK(defaultDevices(SEL_BOTH)[0].name == "LED clasic");
    CHECK(def.sys.lang == LANG_EN);                       // new boards: English
    CHECK(parse(R"({"sys":{"lang":"ro"}})", c, err) && c.sys.lang == LANG_RO);
    CHECK(parse(R"({"sys":{"lang":"xx"}})", c, err) && c.sys.lang == LANG_EN);
    c.sys.lang = LANG_RO;
    JsonDocument j;
    configToJson(c, j.to<JsonObject>(), true);
    CHECK(j["sys"]["lang"] == "ro");
  }


  // ---- digital strip segments
  {
    Config c, def;
    std::string err;
    const char* three = R"({"outputs":{"use":"pix","leds":13},"devices":[
      {"id":"s1","out":"PIX","px":[1,4],"in":["IN1"],"in2":["IN2"]},
      {"id":"s2","out":"PIX","px":[5,9],"in":["IN1"]},
      {"id":"s3","out":"PIX","px":[10,13]}]})";
    CHECK(parse(three, c, err));
    CHECK(c.devs.size() == 3 && c.devs[1].pxFrom == 5 && c.devs[1].pxTo == 9 && c.devs[2].inA.empty());
    JsonDocument j;
    configToJson(c, j.to<JsonObject>(), true);
    CHECK(j["devices"][0]["px"][0] == 1 && j["devices"][0]["px"][1] == 4 && j["devices"][2]["px"][1] == 13);
    Config c2;
    CHECK(configFromJson(j.as<JsonVariantConst>(), def, c2, err) && c2.devs[2].pxFrom == 10);  // round trip
    // overlap
    CHECK(!parse(R"({"outputs":{"use":"pix","leds":13},"devices":[{"id":"a","out":"PIX","px":[1,5]},{"id":"b","out":"PIX","px":[5,9]}]})", c, err) && err.find("suprapune") != std::string::npos);
    // past the end of the strip
    CHECK(!parse(R"({"outputs":{"use":"pix","leds":13},"devices":[{"id":"a","out":"PIX","px":[10,14]}]})", c, err) && err.find("depășesc") != std::string::npos);
    // strip made shorter while the segments stay
    CHECK(!parse(R"({"outputs":{"use":"pix","leds":8}})", c, err, c2));
    // several lights on the strip: each needs a range
    CHECK(!parse(R"({"outputs":{"use":"pix","leds":13},"devices":[{"id":"a","out":"PIX"},{"id":"b","out":"PIX","px":[5,9]}]})", c, err) && err.find("interval") != std::string::npos);
    CHECK(!parse(R"({"outputs":{"use":"pix","leds":13},"devices":[{"id":"a","out":"PIX","px":[5,3]}]})", c, err));
    // gaps are fine, one light with a range alone is fine
    CHECK(parse(R"({"outputs":{"use":"pix","leds":13},"devices":[{"id":"a","out":"PIX","px":[3,6]}]})", c, err));
    // MOS still takes a single light
    CHECK(!parse(R"({"outputs":{"use":"mos"},"devices":[{"id":"a","out":"MOS"},{"id":"b","out":"MOS"}]})", c, err));
    // limit on the number of lights
    std::string many = R"({"outputs":{"use":"pix","leds":100},"devices":[)";
    for (int i = 0; i < 31; ++i) many += std::string(i ? "," : "") + "{\"id\":\"s" + std::to_string(i) + "\",\"out\":\"PIX\",\"px\":[" + std::to_string(i * 3 + 1) + "," + std::to_string(i * 3 + 3) + "]}";
    many += "]}";
    CHECK(!parse(many.c_str(), c, err) && err.find("multe") != std::string::npos);

    // engine: each segment is its own slot with its own range and state
    CHECK(parse(three, c, err));
    for (auto& d : c.devs) d.fadeMs = 0;
    resets = 0;
    Sim s(c.devs);
    CHECK(resets == 1);  // the strip starts from an empty segment list
    s.e.command(1, 1, 0.5f);
    CHECK(segP[1].slot == 1 && segP[1].from == 5 && segP[1].to == 9 && segD[1] > 0 && segD[0] == 0 && segD[2] == 0);
    s.e.command(2, 1, 1.0f);
    CHECK(near(s.e.outDuty(OUT_PIX), segD[2]) && segD[2] > segD[1]);  // indicator = brightest segment
    s.e.command(2, 0, -1);
    CHECK(near(s.e.outDuty(OUT_PIX), segD[1]));
    s.e.command(1, 0, -1);

    // shared button: IN1 drives s1 and s2 (s3 has no button)
    s.e.command(1, 1, -1);                 // s2 on, s1 off
    s.press(I("IN1"), 100);                // short press: any on -> all off
    CHECK(!s.e.state(0).on && !s.e.state(1).on && !s.e.state(2).on);
    s.press(I("IN1"), 100);                // none on -> all on
    CHECK(s.e.state(0).on && s.e.state(1).on && !s.e.state(2).on);
    s.press(I("IN2"), 100);                // IN2 only on s1: toggles s1 alone
    CHECK(!s.e.state(0).on && s.e.state(1).on);
    // long press on the shared button: same direction for all (s1 has up/down, s2 is single-button)
    s.e.command(0, 1, 0.5f);
    s.e.command(1, 1, 1.0f);               // s2 at 100 %: alone it would dim down
    s.press(I("IN1"), 1500);
    CHECK(s.e.state(0).level > 0.6f);      // s1: IN1 is its "up" button
    CHECK(s.e.state(1).level < 0.9f);      // s2 single button at 100 % decides "down" for itself
  }
  {
    // two single-button dimmers on one button: the first one decides the direction for both
    DevCfg a, b;
    a.id = "a"; a.out = OUT_MOS; a.inA = {0}; a.fadeMs = 0;
    b.id = "b"; b.out = OUT_PIX; b.type = DT_RGB; b.inA = {0}; b.fadeMs = 0;
    Sim s({a, b});
    s.e.command(0, 1, 0.3f);
    s.e.command(1, 1, 1.0f);
    s.press(0, 1500);
    CHECK(s.e.state(0).level > 0.3f && s.e.state(1).level >= 0.999f);  // both up (b stays at max)
  }

  printf(fails ? "%d FAILED\n" : "all tests passed\n", fails);
  return fails ? 1 : 0;
}
