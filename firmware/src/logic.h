// Local control logic: wall buttons -> outputs. No Arduino dependencies,
// so it can be unit-tested on a PC (see test/host).
#pragma once
#include <stdint.h>
#include <string>
#include <vector>
#include "hw_map.h"

// DT_SWITCH / DT_DIMMER: on the MOSFET output (classic strip)
// DT_RGB: on the digital output (addressable strip): colour + brightness, dims like a dimmer
enum DevType : uint8_t { DT_SWITCH = 0, DT_DIMMER = 1, DT_RGB = 2 };

// Switch input modes:
//  PUSH   - momentary push button: each press toggles
//  LATCH  - normal (latching) wall switch: every flip toggles (staircase style)
//  FOLLOW - output follows the input (ON while any input is ON)
enum SwMode : uint8_t { SW_PUSH = 0, SW_LATCH = 1, SW_FOLLOW = 2 };

struct Color {
  uint8_t r = 255, g = 255, b = 255, w = 0;
  bool operator==(const Color& o) const { return r == o.r && g == o.g && b == o.b && w == o.w; }
};

// Sequential switch-on / off ("follow me") for the digital strip: pixels light up one after the
// other; switching off removes them in reverse order (the last one lit goes dark first).
enum SeqMode : uint8_t { SEQ_NONE = 0, SEQ_START = 1, SEQ_END = 2, SEQ_CENTER = 3, SEQ_EDGES = 4 };

// What the strip shows besides colour / brightness: the lit part of the strip (sequential effect)
struct PixOut {
  static const uint8_t RESET = 0xFF;  // slot value: the light list changed, drop all segments
  float reveal = 1.0f;      // 0..1 share of the strip (segment) that is lit
  uint8_t mode = SEQ_NONE;  // which part is lit first
  uint16_t from = 0, to = 0;  // digital strip segment, 1-based inclusive; 0 / 0 = whole strip
  uint8_t slot = 0;         // which light of the strip (device index)
};

struct DevCfg {
  std::string id;      // stable id, used for MQTT topics / HA unique_id
  std::string name;    // friendly name
  DevType type = DT_DIMMER;
  uint8_t out = OUT_NONE;
  // switch: inA = all control inputs
  // dimmer / rgb: inA = "up" buttons; inB = "down" buttons.
  //         inB empty -> single-button dimmer (long press alternates direction)
  std::vector<uint8_t> inA, inB;
  SwMode mode = SW_PUSH;
  bool haLight = true;      // switch shown in HA as light (true) or switch (false)
  uint8_t stepPct = 5;      // dim step per tick
  uint16_t tickMs = 100;    // time between dim steps
  uint16_t longMs = 400;    // press longer than this = long press (dimming)
  uint8_t minPct = 0;       // output at 1% brightness
  uint8_t maxPct = 100;     // output at 100% brightness (digital strip: current limit)
  float gamma = 2.0f;       // brightness curve
  // Digital strip: segment of the strip this light drives, 1-based inclusive (0 / 0 = whole strip).
  // Several lights can share the strip, each with its own non-overlapping segment.
  uint16_t pxFrom = 0, pxTo = 0;
  uint16_t fadeMs = 1000;   // soft start / stop / level & colour changes: time for a 0 -> 100 % change (0 = instant)
  uint8_t seq = SEQ_NONE;   // digital strip only: sequential on / off
  uint16_t seqMs = 700;     // time for the whole strip to fill / empty
  // Digital strip with warm + cold white LEDs (set from the output config, not per device)
  bool cct = false;
  uint16_t mirCold = 154;   // mired of the cold LEDs (6500 K)
  uint16_t mirWarm = 370;   // mired of the warm LEDs (2700 K)
  bool restore = true;      // restore last state after power loss
};

struct DevState {
  bool on = false;
  float level = 1.0f;  // brightness 0..1 (remembered while off)
  Color color;         // DT_RGB only (CCT strip: r = cold, w = warm, derived from mired)
  uint16_t mired = 250;  // CCT strip: colour temperature (mired = 1 000 000 / K)
};

// CCT strip: colour temperature -> warm / cold channel levels (the nearer LED at full, the other mixed in)
Color cctColor(const DevCfg& c, uint16_t mired);

inline bool dimmable(DevType t) { return t != DT_SWITCH; }
inline bool seqOn(const DevCfg& c) { return c.type == DT_RGB && c.seq != SEQ_NONE && c.seqMs > 0; }

class Engine {
 public:
  Engine() { for (int i = 0; i < N_OUT; ++i) outOwner_[i] = -1; }
  // duty: 0..1 output level (MOS: PWM duty; PIX: brightness factor applied to color)
  using OutFn = void (*)(uint8_t out, float duty, const Color& c, const PixOut& p, void* ctx);
  using ChangeFn = void (*)(int dev, void* ctx);

  void setCallbacks(OutFn o, ChangeFn c, void* ctx) { outFn_ = o; chFn_ = c; ctx_ = ctx; }

  // Replace the device list. States of devices whose id still exists are kept.
  void configure(const std::vector<DevCfg>& devs);
  // Feed debounced input snapshot (N_IN booleans, true = active).
  void onInputs(const bool* in, uint32_t now);
  // Periodic processing (long presses, dimming ramps).
  void tick(uint32_t now);

  // External command (HA / web). on: -1 keep, 0 off, 1 on. level: <0 keep, else 0..1.
  // color: nullptr = keep (only used by DT_RGB)
  // mired: CCT strip colour temperature, <0 keep
  void command(int dev, int on, float level, const Color* color = nullptr, int mired = -1);
  void setState(int dev, const DevState& s);  // restore without side effects on inputs
  // Change the sequential effect of a strip without reconfiguring (no blink); applies from the next on / off
  void setSeq(int dev, uint8_t mode);

  int count() const { return (int)cfg_.size(); }
  const DevCfg& cfg(int i) const { return cfg_[i]; }
  const DevState& state(int i) const { return st_[i]; }
  float outDuty(uint8_t out) const { return out < N_OUT ? duty_[out] : 0; }
  int find(const std::string& id) const;
  int deviceForOutput(uint8_t out) const { return out < N_OUT ? outOwner_[out] : -1; }

 private:
  struct Rt {
    std::vector<uint32_t> tA, tB;  // press start time (0 = released)
    bool consumed = false;         // a long press happened during this hold
    bool ramping = false;
    int8_t rampDir = 0, lastDir = -1;
    int rampList = 0, rampIdx = -1;  // which button drives the ramp
    uint32_t lastStep = 0;
  };

  void edge(int d, int list, int idx, bool pressed, uint32_t now);
  void startRamp(int d, int list, int idx, uint32_t now);
  void apply(int d, bool notify = true);
  void output(int d);  // write the (fading) current value of device d
  bool anyOn(const DevCfg& c, const bool* in) const;

  std::vector<DevCfg> cfg_;
  std::vector<DevState> st_;
  std::vector<Rt> rt_;
  struct Fx {               // what is on the output right now (fades towards the state)
    float lv = 0;           // 0 = dark
    float c[4] = {255, 255, 255, 0};
    float rev = 1;          // sequential effect: lit share of the strip
    bool shown = false;     // sequential effect: strip is (going) on
    bool init = false;
  };
  std::vector<Fx> fx_;
  uint32_t lastTick_ = 0;
  bool prev_[N_IN] = {};
  // Buttons shared by several lights act on them together
  bool grpOn_[N_IN] = {};    // at release: was any light of this button on
  int8_t grpDir_[N_IN] = {}; // direction of the long press shared by the lights of this button (0 = not decided yet)
  bool grpNow_[N_IN] = {};   // at the latest edge: was any light of this button on
  int grpSize(uint8_t x) const;
  bool grpAnyOn(uint8_t x) const;
  std::vector<float> devDuty_;
  bool init_ = false;
  float duty_[N_OUT] = {};
  int outOwner_[N_OUT];
  OutFn outFn_ = nullptr;
  ChangeFn chFn_ = nullptr;
  void* ctx_ = nullptr;
};
