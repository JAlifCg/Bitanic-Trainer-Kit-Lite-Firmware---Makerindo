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
  m_activeSource = hw::pump::WaterSource::NONE;
  m_phaseStartMs = 0;
  for (uint8_t i = 0; i < kLandValveCount; ++i) {
    m_landActive[i] = false;
    m_landStartMs[i] = 0;
    m_landDurationMs[i] = 0;
    m_landScheduleId[i] = 0;
  }
}

bool IrrigationController::triggerWatering(uint8_t landId,
                                           uint32_t durationSeconds,
                                           hw::pump::WaterSource source,
                                           uint16_t scheduleId) {
  const bool landAlreadyActive = isLandActive(landId);
  const bool isStopping = (m_state == ControllerState::STOPPING_SOURCE_VALVE);
  const char* rejectReason = nullptr;

  if (!safety::validateWateringRequest(landId, durationSeconds, source,
                                       m_activeSource, landAlreadyActive,
                                       isStopping, rejectReason)) {
    Serial.printf("[IRRIGATION] Ditolak: %s\n", rejectReason);
    return false;
  }

  // Buka valve lahan target (tanpa menutup valve lahan lain yang sedang aktif)
  if (!hw::valve::openLandValve(landId)) {
    Serial.println(F("[IRRIGATION] Gagal membuka valve lahan."));
    if (getActiveLandCount() == 0) {
      hw::gpio::allRelaysOff();
    }
    return false;
  }

  const uint8_t idx = landId - 1;
  const uint32_t nowMs = millis();
  m_landActive[idx] = true;
  m_landDurationMs[idx] = durationSeconds * 1000UL;
  m_landStartMs[idx] = nowMs;
  m_landScheduleId[idx] = scheduleId;

  if (m_state == ControllerState::IDLE) {
    m_activeSource = source;
    m_phaseStartMs = nowMs;
    m_state = ControllerState::OPENING_LAND_VALVE;
    Serial.printf(
        "[IRRIGATION] Mulai: Lahan %u (Relay %u ON), sumber=%s, durasi=%lu dtk. "
        "Menunggu interlock %lu ms sebelum valve pompa ON...\n",
        landId, landId, hw::pump::sourceToString(source),
        static_cast<unsigned long>(durationSeconds),
        static_cast<unsigned long>(config::kInterlockDelayMs));
  } else {
    Serial.printf(
        "[IRRIGATION] Tambah paralel: Lahan %u (Relay %u ON), sumber=%s, "
        "durasi=%lu dtk (total aktif=%u).\n",
        landId, landId, hw::pump::sourceToString(source),
        static_cast<unsigned long>(durationSeconds), getActiveLandCount());
  }

  network::mqtt::requestStatusPublish();
  return true;
}

void IrrigationController::stopWatering(uint8_t landId) {
  if (m_state == ControllerState::IDLE ||
      m_state == ControllerState::STOPPING_SOURCE_VALVE) {
    return;
  }

  if (landId == 0) {
    for (uint8_t i = 0; i < kLandValveCount; ++i) {
      m_landActive[i] = false;
      m_landStartMs[i] = 0;
      m_landDurationMs[i] = 0;
      m_landScheduleId[i] = 0;
    }
  } else if (landId >= 1 && landId <= kLandValveCount) {
    const uint8_t idx = landId - 1;
    if (!m_landActive[idx]) {
      return;
    }
    m_landActive[idx] = false;
    m_landStartMs[idx] = 0;
    m_landDurationMs[idx] = 0;
    m_landScheduleId[idx] = 0;
  } else {
    return;
  }

  const uint8_t remainingCount = getActiveLandCount();

  if (remainingCount > 0) {
    // Masih ada lahan lain yang menyiram -> tutup valve lahan ini saja, pompa tetap ON
    hw::valve::closeLandValve(landId);
    network::mqtt::requestStatusPublish();
    Serial.printf(
        "[IRRIGATION] Lahan %u berhenti (sisa %u lahan masih aktif).\n",
        landId, remainingCount);
    return;
  }

  // Semua lahan sudah berhenti
  if (m_state == ControllerState::OPENING_LAND_VALVE) {
    hw::pump::stopAllSources();
    hw::valve::closeLandValve(0);
    m_state = ControllerState::IDLE;
    m_activeSource = hw::pump::WaterSource::NONE;
    network::mqtt::requestStatusPublish();
    Serial.println(F("[IRRIGATION] Penyiraman dihentikan sebelum pompa aktif."));
    return;
  }

  // Step 1 safe stop: matikan pompa/valve sumber (relay 4/5) terlebih dahulu
  hw::pump::stopAllSources();
  m_phaseStartMs = millis();
  m_state = ControllerState::STOPPING_SOURCE_VALVE;
  network::mqtt::requestStatusPublish();
  Serial.printf(
      "[IRRIGATION] Valve pompa OFF. Menunggu interlock %lu ms sebelum "
      "menutup semua valve lahan...\n",
      static_cast<unsigned long>(config::kInterlockDelayMs));
}

void IrrigationController::emergencyStop(const char* reason) {
  safety::emergencyStop(reason);
  m_state = ControllerState::IDLE;
  m_activeSource = hw::pump::WaterSource::NONE;
  m_phaseStartMs = 0;
  for (uint8_t i = 0; i < kLandValveCount; ++i) {
    m_landActive[i] = false;
    m_landStartMs[i] = 0;
    m_landDurationMs[i] = 0;
    m_landScheduleId[i] = 0;
  }
  network::mqtt::requestStatusPublish();
}

void IrrigationController::update() {
  const uint32_t nowMs = millis();

  switch (m_state) {
    case ControllerState::IDLE:
      break;

    case ControllerState::OPENING_LAND_VALVE:
      for (uint8_t i = 0; i < kLandValveCount; ++i) {
        if (m_landActive[i] && !hw::gpio::isLandAutoMode(i + 1)) {
          Serial.printf(
              "[IRRIGATION] Interlock: Lahan %u keluar dari mode AUTO, "
              "menghentikan Lahan %u!\n",
              i + 1, i + 1);
          stopWatering(i + 1);
          if (m_state == ControllerState::IDLE) {
            return;
          }
        }
      }
      if (static_cast<uint32_t>(nowMs - m_phaseStartMs) >=
          config::kInterlockDelayMs) {
        if (!hw::pump::startSource(m_activeSource)) {
          emergencyStop("Gagal mengaktifkan valve sumber/pompa");
          return;
        }
        // Reset start time tiap lahan aktif saat pompa mulai menyala
        for (uint8_t i = 0; i < kLandValveCount; ++i) {
          if (m_landActive[i]) {
            m_landStartMs[i] = nowMs;
          }
        }
        hw::gpio::triggerBuzzer(1, 1000, 0);
        m_phaseStartMs = nowMs;
        m_state = ControllerState::WATERING;
        network::mqtt::requestStatusPublish();
        Serial.printf(
            "[IRRIGATION] Interlock selesai -> Valve %s + Pompa ON (%u lahan aktif).\n",
            hw::pump::sourceToString(m_activeSource), getActiveLandCount());
      }
      break;

    case ControllerState::WATERING:
      for (uint8_t i = 0; i < kLandValveCount; ++i) {
        if (!m_landActive[i]) {
          continue;
        }
        const uint8_t landId = i + 1;
        if (!hw::gpio::isLandAutoMode(landId)) {
          Serial.printf(
              "[IRRIGATION] Interlock: Lahan %u beralih ke mode MANUAL saat "
              "menyiram, menghentikan dengan aman!\n",
              landId);
          stopWatering(landId);
          if (m_state != ControllerState::WATERING) {
            return;
          }
          continue;
        }
        if (static_cast<uint32_t>(nowMs - m_landStartMs[i]) >=
            m_landDurationMs[i]) {
          Serial.printf("[IRRIGATION] Durasi Lahan %u tercapai, menghentikan...\n",
                        landId);
          stopWatering(landId);
          if (m_state != ControllerState::WATERING) {
            return;
          }
        }
      }
      break;

    case ControllerState::STOPPING_SOURCE_VALVE:
      if (static_cast<uint32_t>(nowMs - m_phaseStartMs) >=
          config::kInterlockDelayMs) {
        hw::valve::closeLandValve(0);
        Serial.println(F("[IRRIGATION] Selesai: Semua valve lahan OFF (IDLE)."));
        m_state = ControllerState::IDLE;
        m_activeSource = hw::pump::WaterSource::NONE;
        network::mqtt::requestStatusPublish();
      }
      break;
  }
}

bool IrrigationController::isIdle() const {
  return m_state == ControllerState::IDLE;
}

bool IrrigationController::isLandActive(uint8_t landId) const {
  if (landId < 1 || landId > kLandValveCount) {
    return false;
  }
  return m_landActive[landId - 1];
}

uint8_t IrrigationController::getActiveLandCount() const {
  uint8_t count = 0;
  for (uint8_t i = 0; i < kLandValveCount; ++i) {
    if (m_landActive[i]) {
      count++;
    }
  }
  return count;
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
  for (uint8_t i = 0; i < kLandValveCount; ++i) {
    if (m_landActive[i]) {
      return i + 1;
    }
  }
  return 0;
}

uint16_t IrrigationController::getActiveScheduleId() const {
  for (uint8_t i = 0; i < kLandValveCount; ++i) {
    if (m_landActive[i] && m_landScheduleId[i] > 0) {
      return m_landScheduleId[i];
    }
  }
  return 0;
}

hw::pump::WaterSource IrrigationController::getActiveSource() const {
  return m_activeSource;
}

uint32_t IrrigationController::getLandRemainingSeconds(uint8_t landId) const {
  if (m_state != ControllerState::WATERING || landId < 1 ||
      landId > kLandValveCount) {
    return 0;
  }
  const uint8_t idx = landId - 1;
  if (!m_landActive[idx]) {
    return 0;
  }
  const uint32_t elapsed = static_cast<uint32_t>(millis() - m_landStartMs[idx]);
  if (elapsed >= m_landDurationMs[idx]) {
    return 0;
  }
  return (m_landDurationMs[idx] - elapsed + 999UL) / 1000UL;
}

uint32_t IrrigationController::getRemainingSeconds() const {
  uint32_t maxRem = 0;
  for (uint8_t i = 0; i < kLandValveCount; ++i) {
    const uint32_t rem = getLandRemainingSeconds(i + 1);
    if (rem > maxRem) {
      maxRem = rem;
    }
  }
  return maxRem;
}

}  // namespace control
