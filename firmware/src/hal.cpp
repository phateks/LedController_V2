#include "hal.h"
#include <Arduino.h>
#include <driver/rmt_tx.h>
#include <driver/rmt_encoder.h>

// ---------------------------------------------------------------------------
// Fixed pin map (from led_controller.kicad_sch / production netlist)
//   MCU: ESP32-C3-MINI-1-N4X (4 MB flash), no USB: programming + log on J5 (UART0)
//   MOS: GPIO5 -> R13 220R -> Q1 gate (IRLR7843, R14 10k pull-down), drain on J4 "DIM-"
//   PIX: GPIO4 -> R10 470R -> J3 pin 2 (DATA), J3 pin 1 = VCC (strip supply = board input)
//   IN1: GPIO6 -> R12 100R -> J1 pin 3   ("sus"; switch labelled S2 in the board README, not the PCB button S2)
//   IN2: GPIO7 -> R11 100R -> J1 pin 2   ("jos"; switch labelled S1 in the board README, not the PCB button S1)
//        J1 pin 1 = common. No external pull-ups -> internal pull-ups, button to GND = active
//   Status LED: GPIO3 (LED2 via R7, active high). LED3 = TXD0 activity, LED1 = 3V3 power.
//   PCB buttons: S1 = BOOT (GPIO9, handled in main.cpp), S2 = EN (reset)
// ---------------------------------------------------------------------------

namespace hal {

static const uint8_t PWM_PIN = 5;
static const uint8_t PIX_PIN = 4;
static const uint8_t IN_PIN[N_IN] = {6, 7};
static const uint8_t STATUS_PIN = 3;

static bool raw_[N_IN];
static bool deb_[N_IN];
static uint8_t cnt_[N_IN];
static const uint8_t DEBOUNCE = 3;  // samples (x 10 ms)

static uint8_t sel_ = SEL_BOTH;
static uint16_t freq_ = 1000;
static uint8_t bits_ = 13;
static bool pwmOn_ = false;
static float mosDuty_ = 0;
static uint32_t mosWritten_ = 0xFFFFFFFF;

// ---------------------------------------------------------------- PWM (LEDC)
// Highest resolution the 80 MHz LEDC clock allows at this frequency, capped at 13 bit.
// The C3 timer is 14 bit wide, but at 14 bit "fully on" does not work: Arduino-ESP32 writes
// 2^bits for 100 % and 2^14 overflows the duty register -> the output went OFF at 100 %.
static uint8_t bitsFor(uint16_t hz) {
  uint8_t b = 1;
  while (b < 13 && (80000000UL >> (b + 1)) >= hz) ++b;
  return b;
}

static void pwmStop() {
  if (pwmOn_) ledcDetach(PWM_PIN);
  pwmOn_ = false;
  pinMode(PWM_PIN, OUTPUT);
  digitalWrite(PWM_PIN, LOW);
}

static void pwmSetup() {
  if (!(sel_ & SEL_MOS)) { pwmStop(); return; }
  bits_ = bitsFor(freq_);
  if (pwmOn_) ledcDetach(PWM_PIN);
  pwmOn_ = ledcAttach(PWM_PIN, freq_, bits_);
  mosWritten_ = 0xFFFFFFFF;  // force rewrite at the new resolution
}

// ---------------------------------------------------------------- digital strip (RMT)
// RMT at 10 MHz (100 ns per tick). Timings per chip family:
//                 T0H  T0L  T1H  T1L   (ticks)
//   WS2812(B)      4    9    8    5     800 kHz
//   WS2811         3    9    9    3     800 kHz (12 V strips, 1 IC = 3 LEDs)
//   WS2811 400k    5   20   12   13     400 kHz (old / slow-mode WS2811)
//   SK6812 RGBW    3    9    6    6     800 kHz
struct Timing { uint8_t t0h, t0l, t1h, t1l; };
static const Timing TIMING[] = {{4, 9, 8, 5}, {3, 9, 9, 3}, {5, 20, 12, 13}, {3, 9, 6, 6}};

static rmt_channel_handle_t ch_ = nullptr;
static rmt_encoder_handle_t enc_ = nullptr;
static uint8_t* buf_ = nullptr;      // wire bytes for the whole strip
static size_t bufLen_ = 0;
static uint16_t leds_ = 0;
static uint8_t bpp_ = 3;             // bytes per pixel (3 RGB, 4 RGBW)
static int8_t slot_[4] = {1, 0, 2, -1};  // wire byte k <- colour channel (0 R, 1 G, 2 B, 3 W)
static bool pixOk_ = false;
static bool pixDirty_ = true;
static bool pixBusy_ = false;
static uint32_t pixLast_ = 0;
// One entry per light on the strip (the whole strip, or one segment of it). The frame is
// built from all of them; pixels outside every segment stay dark.
struct Seg {
  bool used = false;
  uint16_t a = 0, b = 0;     // 1-based pixel range, 0 / 0 = whole strip
  float duty = 0;
  Color c;
  float reveal = 1;
  uint8_t mode = SEQ_NONE;
};
static const int MAX_SEG = 32;
static Seg seg_[MAX_SEG];

static void pixStop() {
  if (ch_) {
    if (pixBusy_) rmt_tx_wait_all_done(ch_, 50);
    rmt_disable(ch_);
    rmt_del_channel(ch_);
    ch_ = nullptr;
  }
  if (enc_) { rmt_del_encoder(enc_); enc_ = nullptr; }
  free(buf_);
  buf_ = nullptr;
  bufLen_ = 0;
  pixOk_ = false;
  pixBusy_ = false;
  pinMode(PIX_PIN, OUTPUT);
  digitalWrite(PIX_PIN, LOW);
}

static void pixSetup(const OutCfg& o) {
  pixStop();
  if (!(sel_ & SEL_PIX)) return;

  bpp_ = outRgbw(o) ? 4 : 3;
  for (int k = 0; k < 4; ++k) slot_[k] = -1;
  for (size_t k = 0; k < o.order.size() && k < bpp_; ++k) {
    char c = o.order[k];
    // R G B W = colour channels; CCT strips: C = cold (carried in r), W = warm (in w), X = unused
    slot_[k] = c == 'R' || c == 'C' ? 0 : c == 'G' ? 1 : c == 'B' ? 2 : c == 'W' ? 3 : -1;
  }
  leds_ = o.leds;
  bufLen_ = (size_t)leds_ * bpp_;
  buf_ = (uint8_t*)calloc(bufLen_, 1);
  if (!buf_) { Serial.println("[pix] no memory for the strip buffer"); bufLen_ = 0; return; }

  rmt_tx_channel_config_t tc = {};
  tc.gpio_num = (gpio_num_t)PIX_PIN;
  tc.clk_src = RMT_CLK_SRC_DEFAULT;
  tc.resolution_hz = 10000000;
  tc.mem_block_symbols = 96;  // both C3 TX blocks: fewer refill interrupts -> no glitches with WiFi busy
  tc.trans_queue_depth = 2;
  if (rmt_new_tx_channel(&tc, &ch_) != ESP_OK) {
    tc.mem_block_symbols = 48;
    if (rmt_new_tx_channel(&tc, &ch_) != ESP_OK) { Serial.println("[pix] RMT channel failed"); pixStop(); return; }
  }

  const Timing& t = TIMING[o.chip <= CHIP_SK6812 ? o.chip : 0];
  rmt_bytes_encoder_config_t bc = {};
  bc.bit0.level0 = 1; bc.bit0.duration0 = t.t0h; bc.bit0.level1 = 0; bc.bit0.duration1 = t.t0l;
  bc.bit1.level0 = 1; bc.bit1.duration0 = t.t1h; bc.bit1.level1 = 0; bc.bit1.duration1 = t.t1l;
  bc.flags.msb_first = 1;
  if (rmt_new_bytes_encoder(&bc, &enc_) != ESP_OK || rmt_enable(ch_) != ESP_OK) {
    Serial.println("[pix] RMT encoder failed");
    pixStop();
    return;
  }
  pixOk_ = true;
  pixDirty_ = true;
  Serial.printf("[pix] %u x %s, order %s, %u bytes\n", leds_, chipName(o.chip), o.order.c_str(), (unsigned)bufLen_);
}

// Brightness-scaled colour -> one pixel pattern -> whole strip, then send (async).
static void pixFlush(uint32_t now) {
  if (!pixOk_) return;
  if (pixBusy_) {
    if (rmt_tx_wait_all_done(ch_, 0) != ESP_OK) return;  // previous frame still going out
    pixBusy_ = false;
  }
  // Refresh every 2 s even without changes: a strip powered later / disturbed by noise recovers
  if (!pixDirty_ && now - pixLast_ < 2000) return;

  static const uint8_t ZERO[4] = {0, 0, 0, 0};
  memset(buf_, 0, bufLen_);
  for (int sg = 0; sg < MAX_SEG; ++sg) {
    const Seg& g = seg_[sg];
    if (!g.used || g.duty <= 0) continue;
    // Brightness-scaled colour -> one pixel pattern for this segment
    uint8_t ch[4] = {g.c.r, g.c.g, g.c.b, g.c.w};
    uint8_t px[4];
    for (int k = 0; k < bpp_; ++k) {
      int s = slot_[k];
      uint8_t v = s >= 0 ? ch[s] : 0;
      uint32_t o = (uint32_t)(v * g.duty + 0.5f);
      if (o == 0 && v > 0) o = 1;  // lowest dim step stays visible
      px[k] = o > 255 ? 255 : (uint8_t)o;
    }
    int a = g.a ? g.a - 1 : 0, b = g.b ? g.b : leds_;  // [a, b) 0-based
    if (b > leds_) b = leds_;
    if (a >= b) continue;
    // Lit part of the segment (sequential on/off effect)
    const int n = b - a;
    const float r = g.reveal < 0 ? 0 : g.reveal > 1 ? 1 : g.reveal;
    const int lit = (int)(r * n + 0.5f);
    const float half = n / 2.0f, mid = (n - 1) / 2.0f;
    for (int i = 0; i < n; ++i) {
      bool on;
      switch (g.mode) {
        case SEQ_START:  on = i < lit; break;
        case SEQ_END:    on = i >= n - lit; break;
        case SEQ_CENTER: on = fabsf(i - mid) < r * half; break;          // middle -> both ends
        case SEQ_EDGES:  on = fabsf(i - mid) >= (1.0f - r) * half; break;  // both ends -> middle
        default:         on = true;
      }
      memcpy(buf_ + (size_t)(a + i) * bpp_, on ? px : ZERO, bpp_);
    }
  }
  rmt_transmit_config_t txc = {};
  txc.loop_count = 0;
  if (rmt_transmit(ch_, enc_, buf_, bufLen_, &txc) == ESP_OK) {
    pixBusy_ = true;
    pixDirty_ = false;
    pixLast_ = now;
  }
}

// ---------------------------------------------------------------- init
void begin(uint16_t pwmFreq, const OutCfg& out) {
  pinMode(STATUS_PIN, OUTPUT);
  digitalWrite(STATUS_PIN, LOW);
  for (int i = 0; i < N_IN; ++i) pinMode(IN_PIN[i], INPUT_PULLUP);
  freq_ = pwmFreq;
  configureOutputs(out);
  delayMicroseconds(50);
  // Prime the debouncer with the real state (no fake edge at power-up).
  poll(millis());
  for (int i = 0; i < N_IN; ++i) { deb_[i] = raw_[i]; cnt_[i] = 0; }
}

void configureOutputs(const OutCfg& out) {
  sel_ = out.sel;
  mosDuty_ = 0;
  for (auto& g : seg_) g = Seg();
  pixDirty_ = true;
  pwmSetup();
  pixSetup(out);
  flush(millis());
}

void setPwmFrequency(uint16_t hz) {
  if (hz == freq_) return;
  freq_ = hz;
  pwmSetup();
}

uint16_t pwmFrequency() { return freq_; }
uint8_t pwmBits() { return bits_; }
bool pixOk() { return pixOk_; }
uint16_t pixCount() { return pixOk_ ? leds_ : 0; }

// ---------------------------------------------------------------- inputs
void poll(uint32_t) {
  for (int k = 0; k < N_IN; ++k) raw_[k] = digitalRead(IN_PIN[k]) == LOW;
  for (int i = 0; i < N_IN; ++i) {
    if (raw_[i] == deb_[i]) cnt_[i] = 0;
    else if (++cnt_[i] >= DEBOUNCE) { deb_[i] = raw_[i]; cnt_[i] = 0; }
  }
}

const bool* inputs() { return deb_; }

// ---------------------------------------------------------------- outputs
void setOutput(uint8_t out, float duty, const Color& c, const PixOut& p) {
  if (duty < 0) duty = 0;
  if (duty > 1) duty = 1;
  if (out == OUT_MOS) {
    mosDuty_ = duty;
  } else if (out == OUT_PIX) {
    if (p.slot == PixOut::RESET) {  // the light list changed: forget every segment
      for (auto& g : seg_) g = Seg();
      pixDirty_ = true;
      return;
    }
    if (p.slot >= MAX_SEG) return;
    Seg& g = seg_[p.slot];
    if (!g.used || duty != g.duty || !(c == g.c) || p.reveal != g.reveal || p.mode != g.mode || p.from != g.a || p.to != g.b)
      pixDirty_ = true;
    g.used = true;
    g.a = p.from;
    g.b = p.to;
    g.duty = duty;
    g.c = c;
    g.reveal = p.reveal;
    g.mode = p.mode;
  }
}

void flush(uint32_t now) {
  if (pwmOn_) {
    uint32_t max = (1UL << bits_) - 1;  // writing max = fully on (Arduino-ESP32 3.x)
    uint32_t v = (uint32_t)(mosDuty_ * max + 0.5f);
    if (v != mosWritten_) {
      ledcWrite(PWM_PIN, v);
      mosWritten_ = v;
    }
  }
  pixFlush(now);
}

void statusLed(bool on) { digitalWrite(STATUS_PIN, on ? HIGH : LOW); }

}  // namespace hal
