// Hardware access layer for the LED Controller V2 (fixed, not configurable).
#pragma once
#include <stdint.h>
#include "hw_map.h"
#include "config.h"

namespace hal {

void begin(uint16_t pwmFreq, const OutCfg& out);
// Enable / disable the outputs and (re)configure the digital strip (chip, length, order)
void configureOutputs(const OutCfg& out);
void setPwmFrequency(uint16_t hz);
uint16_t pwmFrequency();
uint8_t pwmBits();                  // PWM resolution in use (depends on the frequency)
bool pixOk();                       // digital strip driver running (false if disabled or init failed)
uint16_t pixCount();
// Read the buttons, debounce. Call every ~10 ms.
void poll(uint32_t now);
const bool* inputs();               // N_IN debounced states, true = active (pressed)
// Set an output. MOS: duty 0..1. PIX: brightness 0..1 applied to color. Buffered, written by flush().
void setOutput(uint8_t out, float duty, const Color& c, const PixOut& p = PixOut());
void flush(uint32_t now);
void statusLed(bool on);

}  // namespace hal
