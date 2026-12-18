#pragma once

#include <Arduino.h>

#include "config/pins.h"
#include "hardware/pump.h"

namespace control {

enum class ControllerState : uint8_t {
  IDLE = 0,
  OPENING_LAND_VALVE = 1,
  WATERING = 2,
  STOPPING_SOURCE_VALVE = 3
};

class IrrigationController {
 public:
  void init();

  /**
   * @brief Trigger penyiraman dengan interlock 1 detik antara pembukaan valve lahan
   * (relay 1..3) dan valve pompa air/pupuk (relay 4/5).
   * Mendukung multi-laci paralel selama sumber pompa sama.
   *
   * @param landId Nomor lahan (1..3) -> relay 1..3
   * @param durationSeconds Durasi penyiraman dalam detik (1..1800)
   * @param source Sumber penyiraman: AIR (relay 4) atau PUPUK (relay 5)
   * @param scheduleId ID jadwal jika dipicu scheduler, 0 jika manual/serial
   */
  bool triggerWatering(uint8_t landId, uint32_t durationSeconds,
                       hw::pump::WaterSource source = hw::pump::WaterSource::AIR,
                       uint16_t scheduleId = 0);

  void stopWatering(uint8_t landId = 0);
  void emergencyStop(const char* reason);
  void update();

  bool isIdle() const;
  bool isLandActive(uint8_t landId) const;
  uint8_t getActiveLandCount() const;
  ControllerState getState() const;
  const char* getStateString() const;
  uint8_t getActiveLand() const;
  uint16_t getActiveScheduleId() const;
  hw::pump::WaterSource getActiveSource() const;
  uint32_t getRemainingSeconds() const;
  uint32_t getLandRemainingSeconds(uint8_t landId) const;

 private:
  ControllerState m_state = ControllerState::IDLE;
  hw::pump::WaterSource m_activeSource = hw::pump::WaterSource::NONE;
  uint32_t m_phaseStartMs = 0;
  bool m_landActive[kLandValveCount] = {false, false, false};
  uint32_t m_landStartMs[kLandValveCount] = {0, 0, 0};
  uint32_t m_landDurationMs[kLandValveCount] = {0, 0, 0};
  uint16_t m_landScheduleId[kLandValveCount] = {0, 0, 0};
};

extern IrrigationController irrigationController;

}  // namespace control
