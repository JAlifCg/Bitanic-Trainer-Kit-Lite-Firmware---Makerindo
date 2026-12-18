#pragma once

#include <Arduino.h>

namespace hw::valve {

/**
 * @brief Open a land valve (1..3 -> relay1..relay3) without closing other active land valves.
 */
bool openLandValve(uint8_t landId);

/**
 * @brief Close a specific land valve (1..3) or all land valves (landId = 0).
 */
void closeLandValve(uint8_t landId = 0);

/**
 * @brief Returns first active land valve ID (1..3), or 0 if all land valves are closed.
 */
uint8_t getActiveLandValve();

/**
 * @brief Returns bitmask of active land valves (bit 0 = Lahan 1, bit 1 = Lahan 2, bit 2 = Lahan 3).
 */
uint8_t getActiveLandMask();

bool isLandValveOpen(uint8_t landId);

}  // namespace hw::valve
