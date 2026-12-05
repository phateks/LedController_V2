// Fixed hardware map of the LED Controller V2 (KiCad project led_controller, ESP32-C3-MINI-1).
// This file describes what physically exists. The user configuration can only
// reference these channels; it can never add or change them.
#pragma once
#include <stdint.h>
#include <stddef.h>

// Inputs  IN1..IN2 : momentary push buttons on J1 (IO6 / IO7), active low
// Outputs MOS      : low-side MOSFET PWM (classic single-colour LED strip, J4 DIM-)
//         PIX      : addressable LED data line (digital strip WS281x / SK6812, J3 DATA)
constexpr uint8_t N_IN = 2;
constexpr uint8_t N_OUT = 2;
constexpr uint8_t OUT_MOS = 0;
constexpr uint8_t OUT_PIX = 1;
constexpr uint8_t OUT_NONE = 0xFF;
constexpr uint8_t IN_NONE = 0xFF;

// Which outputs are in use (hardware selection, set in the web UI)
enum OutSel : uint8_t { SEL_MOS = 1, SEL_PIX = 2, SEL_BOTH = 3 };

// Parse "IN2", "MOS", "PIX" (case-insensitive). Returns linear index or IN_NONE / OUT_NONE.
uint8_t parseInput(const char* s);
uint8_t parseOutput(const char* s);
// Write the channel name into buf ("IN2" / "MOS"). Returns buf.
const char* inputName(uint8_t lin, char* buf, size_t n);
const char* outputName(uint8_t lin, char* buf, size_t n);

inline bool outputEnabled(uint8_t lin, uint8_t sel) { return lin < N_OUT && (sel & (1u << lin)); }
