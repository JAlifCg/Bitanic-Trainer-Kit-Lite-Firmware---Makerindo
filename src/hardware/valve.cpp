#include "hardware/valve.h"

#include "config/pins.h"
#include "hardware/gpio.h"

namespace hw::valve {

bool openLandValve(uint8_t landId) {
  if (landId < 1 || landId > kLandValveCount) {
    return false;
  }

  hw::gpio::setRelay(landId - 1, true);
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

uint8_t getActiveLandMask() {
  uint8_t mask = 0;
  for (uint8_t i = 0; i < kLandValveCount; ++i) {
    if (hw::gpio::getRelayState(i)) {
      mask |= static_cast<uint8_t>(1U << i);
    }
  }
  return mask;
}

bool isLandValveOpen(uint8_t landId) {
  if (landId < 1 || landId > kLandValveCount) {
    return false;
  }
  return hw::gpio::getRelayState(landId - 1);
}

}  // namespace hw::valve
