#pragma once

#include <Arduino.h>

#include "hardware/pump.h"

namespace control::safety {

bool validateWateringRequest(uint8_t landId, uint32_t durationSeconds,
                             hw::pump::WaterSource source, bool isBusy,
                             const char*& rejectReason);

void emergencyStop(const char* reason);
bool isFaulted();
void clearFault();

}  // namespace control::safety
