#include "hardware/valve.h"

#include "config/pins.h"
#include "hardware/gpio.h"

namespace hw::valve {

bool openLandValve(uint8_t landId) {
  if (landId < 1 || landId > kLandValveCount) {
    return false;
  }

  // Enforce single-valve rule: close all other land valves first
  for (uint8_t i = 0; i < kLandValveCount; ++i) {
    const uint8_t currentId = i + 1;
    hw::gpio::setRelay(i, currentId == landId);
  }
  return true;
}

void closeLandValve(uint8_t landId) {
  if (landId == 0) {
    for (uint8_t i = 0; i < kLandValveCount; ++i) {
      hw::gpio::setRelay(i, false);
    }
    return;
  }
  if (landId >= 1 && landId <= kLandValveCount) {
    hw::gpio::setRelay(landId - 1, false);
  }
}

uint8_t getActiveLandValve() {
  for (uint8_t i = 0; i < kLandValveCount; ++i) {
    if (hw::gpio::getRelayState(i)) {
      return i + 1;
    }
  }
  return 0;
}

bool isLandValveOpen(uint8_t landId) {
  if (landId < 1 || landId > kLandValveCount) {
    return false;
  }
  return hw::gpio::getRelayState(landId - 1);
}

}  // namespace hw::valve
