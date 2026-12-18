#pragma once

#include <Arduino.h>

#include "hardware/pump.h"

namespace control::safety {

bool validateWateringRequest(uint8_t landId, uint32_t durationSeconds,
                             hw::pump::WaterSource source,
                             hw::pump::WaterSource activeSource,
                             bool landAlreadyActive, bool isStopping,
                             const char*& rejectReason);

void emergencyStop(const char* reason);
bool isFaulted();
void clearFault();

}  // namespace control::safety
