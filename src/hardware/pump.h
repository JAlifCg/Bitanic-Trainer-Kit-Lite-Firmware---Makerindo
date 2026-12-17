#pragma once

#include <Arduino.h>

namespace hw::pump {

enum class WaterSource : uint8_t {
  NONE = 0,
  AIR = 1,    // relay4 (GPIO 10) - Valve Air + Pompa (hardware-coupled)
  PUPUK = 2   // relay5 (GPIO 3)  - Valve Pupuk + Pompa (hardware-coupled)
};

const char* sourceToString(WaterSource source);
bool startSource(WaterSource source);
void stopAllSources();
WaterSource getActiveSource();
bool isAnySourceActive();

}  // namespace hw::pump
