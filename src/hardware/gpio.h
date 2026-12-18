#pragma once

#include <Arduino.h>

namespace hw::gpio {

void initAllSafe();
void setRelay(uint8_t relayIndex, bool enabled);
bool getRelayState(uint8_t relayIndex);
void allRelaysOff();

// Land Auto/Non-Auto selector input (LED 1-3 pins as INPUT_PULLUP; LOW = AUTO)
void updateLandModeInputs();
bool consumeLandModeChanged();
bool isLandAutoMode(uint8_t landId);

// Non-blocking thread-safe buzzer pattern trigger & updater
void triggerBuzzer(uint8_t count, uint16_t onMs, uint16_t offMs = 150,
                   uint16_t freqHz = 2000);
void updateBuzzer();
bool isBuzzerIdle();

}  // namespace hw::gpio
