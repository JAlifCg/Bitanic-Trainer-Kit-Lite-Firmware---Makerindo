#pragma once

#include <Arduino.h>

namespace hw::valve {

/**
 * @brief Open a single land valve (1..3 -> relay1..relay3).
 * Ensures mutually exclusive land valve activation (only 1 land valve open at a time).
 */
bool openLandValve(uint8_t landId);

/**
 * @brief Close a specific land valve (1..3) or all land valves (landId = 0).
 */
void closeLandValve(uint8_t landId = 0);

/**
 * @brief Returns active land valve ID (1..3), or 0 if all land valves are closed.
 */
uint8_t getActiveLandValve();

bool isLandValveOpen(uint8_t landId);

}  // namespace hw::valve
