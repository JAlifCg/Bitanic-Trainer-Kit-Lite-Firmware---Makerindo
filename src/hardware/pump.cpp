#include "hardware/pump.h"

#include "hardware/gpio.h"

namespace hw::pump {

static constexpr uint8_t kRelayAirIndex = 4;    // relay5 (index 4, GPIO 3)
static constexpr uint8_t kRelayPupukIndex = 5;  // relay6 (index 5, GPIO 4)

const char* sourceToString(WaterSource source) {
  switch (source) {
    case WaterSource::AIR:
      return "AIR";
    case WaterSource::PUPUK:
      return "PUPUK";
    default:
      return "NONE";
  }
}

bool startSource(WaterSource source) {
  if (source == WaterSource::AIR) {
    hw::gpio::setRelay(kRelayPupukIndex, false);
    hw::gpio::setRelay(kRelayAirIndex, true);
    return true;
  }
  if (source == WaterSource::PUPUK) {
    hw::gpio::setRelay(kRelayAirIndex, false);
    hw::gpio::setRelay(kRelayPupukIndex, true);
    return true;
  }
  return false;
}

void stopAllSources() {
  hw::gpio::setRelay(kRelayAirIndex, false);
  hw::gpio::setRelay(kRelayPupukIndex, false);
}

WaterSource getActiveSource() {
  if (hw::gpio::getRelayState(kRelayAirIndex)) {
    return WaterSource::AIR;
  }
  if (hw::gpio::getRelayState(kRelayPupukIndex)) {
    return WaterSource::PUPUK;
  }
  return WaterSource::NONE;
}

bool isAnySourceActive() {
  return getActiveSource() != WaterSource::NONE;
}

}  // namespace hw::pump
