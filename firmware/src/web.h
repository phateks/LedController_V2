#pragma once
#include <Arduino.h>

namespace web {

void begin();
// Push live updates to connected browsers (inputs, device states, status).
void loop(uint32_t now, uint32_t changedDevs);
// The config was changed outside the UI (effect from HA): browsers reload it
void configChanged();

}  // namespace web
