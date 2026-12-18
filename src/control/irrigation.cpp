#include "control/irrigation.h"

#include "config/config.h"
#include "control/safety.h"
#include "hardware/gpio.h"
#include "hardware/valve.h"
#include "network/mqtt_client.h"

namespace control {

IrrigationController irrigationController;

void IrrigationController::init() {
  hw::gpio::allRelaysOff();
  m_state = ControllerState::IDLE;
  m_activeLand = 0;
  m_activeScheduleId = 0;
  m_activeSource = hw::pump::WaterSource::NONE;
  m_durationMs = 0;
  m_phaseStartMs = 0;
}

bool IrrigationController::triggerWatering(uint8_t landId,
                                           uint32_t durationSeconds,
                                           hw::pump::WaterSource source,
                                           uint16_t scheduleId) {
  const char* rejectReason = nullptr;
  if (!safety::validateWateringRequest(landId, durationSeconds, source,
                                       !isIdle(), rejectReason)) {
    Serial.printf("[IRRIGATION] Ditolak: %s\n", rejectReason);
    return false;
  }

  // Step 1: Open target land valve (relay 1..3)
  if (!hw::valve::openLandValve(landId)) {
    Serial.println(F("[IRRIGATION] Gagal membuka valve lahan."));
    hw::gpio::allRelaysOff();
    return false;
  }

  m_activeLand = landId;
  m_activeSource = source;
  m_activeScheduleId = scheduleId;
  m_durationMs = durationSeconds * 1000UL;
  m_phaseStartMs = millis();
  m_state = ControllerState::OPENING_LAND_VALVE;
  network::mqtt::requestStatusPublish();

  Serial.printf(
      "[IRRIGATION] Mulai: Lahan %u (Relay %u ON), sumber=%s, durasi=%lu dtk. "
      "Menunggu interlock %lu ms sebelum valve pompa ON...\n",
      landId, landId, hw::pump::sourceToString(source),
      static_cast<unsigned long>(durationSeconds),
      static_cast<unsigned long>(config::kInterlockDelayMs));
  return true;
}

void IrrigationController::stopWatering() {
  if (m_state == ControllerState::IDLE ||
      m_state == ControllerState::STOPPING_SOURCE_VALVE) {
    return;
  }

  if (m_state == ControllerState::OPENING_LAND_VALVE) {
    // Source valve wasn't opened yet, safe to close land valve immediately
    hw::pump::stopAllSources();
    hw::valve::closeLandValve(0);
    m_state = ControllerState::IDLE;
    m_activeLand = 0;
    m_activeScheduleId = 0;
    m_activeSource = hw::pump::WaterSource::NONE;
    network::mqtt::requestStatusPublish();
    Serial.println(F("[IRRIGATION] Penyiraman dihentikan sebelum pompa aktif."));
    return;
  }

  // Step 1 of safe stop: turn off source/pump valve (relay 4/5) first
  hw::pump::stopAllSources();
  m_phaseStartMs = millis();
  m_state = ControllerState::STOPPING_SOURCE_VALVE;
  network::mqtt::requestStatusPublish();
  Serial.printf(
      "[IRRIGATION] Valve pompa OFF. Menunggu interlock %lu ms sebelum "
      "menutup valve Lahan %u...\n",
      static_cast<unsigned long>(config::kInterlockDelayMs), m_activeLand);
}

void IrrigationController::emergencyStop(const char* reason) {
  safety::emergencyStop(reason);
  m_state = ControllerState::IDLE;
  m_activeLand = 0;
  m_activeScheduleId = 0;
  m_activeSource = hw::pump::WaterSource::NONE;
  m_durationMs = 0;
  network::mqtt::requestStatusPublish();
}

void IrrigationController::update() {
  const uint32_t nowMs = millis();

  switch (m_state) {
    case ControllerState::IDLE:
      break;

    case ControllerState::OPENING_LAND_VALVE:
      if (!hw::gpio::isLandAutoMode(m_activeLand)) {
        Serial.printf(
            "[IRRIGATION] Interlock: Lahan %u keluar dari mode AUTO, "
            "menghentikan penyiraman!\n",
            m_activeLand);
        stopWatering();
        break;
      }
      if (static_cast<uint32_t>(nowMs - m_phaseStartMs) >=
          config::kInterlockDelayMs) {
        if (!hw::pump::startSource(m_activeSource)) {
          emergencyStop("Gagal mengaktifkan valve sumber/pompa");
          return;
        }
        // Buzzer bunyi 1 detik saat pompa/valve sumber menyala
        hw::gpio::triggerBuzzer(1, 1000, 0);
        m_phaseStartMs = nowMs;
        m_state = ControllerState::WATERING;
        network::mqtt::requestStatusPublish();
        Serial.printf(
            "[IRRIGATION] Interlock selesai -> Valve %s + Pompa ON selama %lu "
            "detik.\n",
            hw::pump::sourceToString(m_activeSource),
            static_cast<unsigned long>(m_durationMs / 1000UL));
      }
      break;

    case ControllerState::WATERING:
      if (!hw::gpio::isLandAutoMode(m_activeLand)) {
        Serial.printf(
            "[IRRIGATION] Interlock: Lahan %u beralih ke mode MANUAL saat "
            "menyiram, menghentikan dengan aman!\n",
            m_activeLand);
        stopWatering();
        break;
      }
      if (static_cast<uint32_t>(nowMs - m_phaseStartMs) >= m_durationMs) {
        Serial.println(F("[IRRIGATION] Durasi tercapai, menghentikan..."));
        stopWatering();
      }
      break;

    case ControllerState::STOPPING_SOURCE_VALVE:
      if (static_cast<uint32_t>(nowMs - m_phaseStartMs) >=
          config::kInterlockDelayMs) {
        hw::valve::closeLandValve(0);
        Serial.printf("[IRRIGATION] Selesai: Valve Lahan %u OFF (IDLE).\n",
                      m_activeLand);
        m_state = ControllerState::IDLE;
        m_activeLand = 0;
        m_activeScheduleId = 0;
        m_activeSource = hw::pump::WaterSource::NONE;
        m_durationMs = 0;
        network::mqtt::requestStatusPublish();
      }
      break;
  }
}

bool IrrigationController::isIdle() const {
  return m_state == ControllerState::IDLE;
}

ControllerState IrrigationController::getState() const {
  return m_state;
}

const char* IrrigationController::getStateString() const {
  switch (m_state) {
    case ControllerState::IDLE:
      return "idle";
    case ControllerState::OPENING_LAND_VALVE:
      return "opening_land_valve";
    case ControllerState::WATERING:
      return "watering";
    case ControllerState::STOPPING_SOURCE_VALVE:
      return "stopping_source_valve";
    default:
      return "unknown";
  }
}

uint8_t IrrigationController::getActiveLand() const {
  return m_activeLand;
}

uint16_t IrrigationController::getActiveScheduleId() const {
  return m_activeScheduleId;
}

hw::pump::WaterSource IrrigationController::getActiveSource() const {
  return m_activeSource;
}

uint32_t IrrigationController::getRemainingSeconds() const {
  if (m_state != ControllerState::WATERING) {
    return 0;
  }
  const uint32_t elapsed = static_cast<uint32_t>(millis() - m_phaseStartMs);
  if (elapsed >= m_durationMs) {
    return 0;
  }
  return (m_durationMs - elapsed + 999UL) / 1000UL;
}

}  // namespace control
