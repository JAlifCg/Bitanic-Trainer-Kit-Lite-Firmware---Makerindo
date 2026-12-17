#pragma once

#include <Arduino.h>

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
   *
   * @param landId Nomor lahan (1..3) -> relay 1..3
   * @param durationSeconds Durasi penyiraman dalam detik (1..1800)
   * @param source Sumber penyiraman: AIR (relay 4) atau PUPUK (relay 5)
   * @param scheduleId ID jadwal jika dipicu scheduler, 0 jika manual/serial
   */
  bool triggerWatering(uint8_t landId, uint32_t durationSeconds,
                       hw::pump::WaterSource source = hw::pump::WaterSource::AIR,
                       uint16_t scheduleId = 0);

  void stopWatering();
  void emergencyStop(const char* reason);
  void update();

  bool isIdle() const;
  ControllerState getState() const;
  const char* getStateString() const;
  uint8_t getActiveLand() const;
  uint16_t getActiveScheduleId() const;
  hw::pump::WaterSource getActiveSource() const;
  uint32_t getRemainingSeconds() const;

 private:
  ControllerState m_state = ControllerState::IDLE;
  uint8_t m_activeLand = 0;
  uint16_t m_activeScheduleId = 0;
  hw::pump::WaterSource m_activeSource = hw::pump::WaterSource::NONE;
  uint32_t m_durationMs = 0;
  uint32_t m_phaseStartMs = 0;
};

extern IrrigationController irrigationController;

}  // namespace control
