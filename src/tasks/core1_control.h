#pragma once

#include <Arduino.h>

#include "hardware/pump.h"
#include "storage/schedule_storage.h"

namespace tasks::core1 {

void startTask();
bool enqueueStartWatering(uint8_t landId, uint32_t durationSeconds,
                          hw::pump::WaterSource source);
bool enqueueStopWatering();
bool enqueueEmergencyStop();
bool enqueueRelayToggle(uint8_t relayIndex);
bool enqueueScheduleUpdate(const storage::ScheduleSet& newSet,
                           const char* messageId);

}  // namespace tasks::core1
