#pragma once
#include <Arduino.h>

namespace mqtt {

void begin();
void loop(uint32_t now);         // connect / reconnect, publish discovery after config changes
bool connected();
const char* stateText();         // human readable connection state
void publishDevice(int dev);     // state of one device

}  // namespace mqtt
