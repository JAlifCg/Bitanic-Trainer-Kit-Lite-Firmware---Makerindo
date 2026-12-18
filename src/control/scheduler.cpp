#include "control/scheduler.h"

#include "control/irrigation.h"
#include "hardware/pump.h"
#include "hardware/rtc.h"

namespace control {

LocalScheduler localScheduler;

void LocalScheduler::init() {
  m_storage.init();
  if (!m_storage.load(m_activeSet)) {
    memset(&m_activeSet, 0, sizeof(m_activeSet));
    m_activeSet.schemaVersion = config::kScheduleSchemaVersion;
    Serial.println(F("[SCHEDULER] Menggunakan jadwal kosong default."));
  } else {
    Serial.printf("[SCHEDULER] Memuat %u jadwal dari NVS (rev %lu).\n",
                  m_activeSet.count,
                  static_cast<unsigned long>(m_activeSet.revision));
  }
}

void LocalScheduler::update() {
  checkPendingApply();

  const uint32_t nowMs = millis();
  if (static_cast<uint32_t>(nowMs - m_lastCheckMs) < 1000UL) {
    return;
  }
  m_lastCheckMs = nowMs;

  evaluateSchedules();
}

void LocalScheduler::checkPendingApply() {
  if (!m_hasPending || !irrigationController.isIdle()) {
    return;
  }
  m_activeSet = m_pendingSet;
  m_hasPending = false;
  Serial.printf("[SCHEDULER] Jadwal pending rev %lu (msg=%s) diaktifkan.\n",
                static_cast<unsigned long>(m_activeSet.revision),
                m_pendingMessageId);
}

void LocalScheduler::evaluateSchedules() {
  if (!hw::rtc::isTimeValid()) {
    return;
  }
  if (!irrigationController.isIdle()) {
    return;
  }

  const DateTime now = hw::rtc::now();
  // RTClib dayOfTheWeek(): 0=Sunday, 1=Monday .. 6=Saturday
  // daysMask bit: 0=Monday .. 6=Sunday
  const uint8_t dow = now.dayOfTheWeek();
  const uint8_t dayBit = (dow == 0) ? 6 : (dow - 1);
  const uint32_t todayKey =
      static_cast<uint32_t>(now.year()) * 10000UL +
      static_cast<uint32_t>(now.month()) * 100UL +
      static_cast<uint32_t>(now.day());

  for (uint8_t i = 0; i < m_activeSet.count; ++i) {
    const storage::WateringSchedule& sched = m_activeSet.entries[i];
    if (!sched.enabled) {
      continue;
    }
    if ((sched.daysMask & (1U << dayBit)) == 0) {
      continue;
    }
    if (sched.hour != now.hour() || sched.minute != now.minute()) {
      continue;
    }
    if (m_storage.getLastExecutedDate(sched.id) == todayKey) {
      continue;
    }

    const hw::pump::WaterSource src = (sched.pumpId == 2)
                                          ? hw::pump::WaterSource::PUPUK
                                          : hw::pump::WaterSource::AIR;
    if (irrigationController.triggerWatering(sched.valveId,
                                             sched.durationSeconds, src,
                                             sched.id)) {
      m_storage.setLastExecutedDate(sched.id, todayKey);
      Serial.printf("[SCHEDULER] Jadwal ID %u (Lahan %u) dijalankan.\n",
                    sched.id, sched.valveId);
    }
  }
}

bool LocalScheduler::stagePendingScheduleSet(const storage::ScheduleSet& newSet,
                                             const char* messageId) {
  if (!m_storage.saveAndVerify(newSet)) {
    return false;
  }
  if (irrigationController.isIdle()) {
    m_activeSet = newSet;
    m_hasPending = false;
  } else {
    m_pendingSet = newSet;
    snprintf(m_pendingMessageId, sizeof(m_pendingMessageId), "%s",
             messageId ? messageId : "");
    m_hasPending = true;
  }
  return true;
}

bool LocalScheduler::applyScheduleSetNow(const storage::ScheduleSet& newSet) {
  if (!m_storage.saveAndVerify(newSet)) {
    return false;
  }
  m_activeSet = newSet;
  m_hasPending = false;
  return true;
}

const storage::ScheduleSet& LocalScheduler::getActiveScheduleSet() const {
  return m_activeSet;
}

bool LocalScheduler::hasPendingUpdate() const {
  return m_hasPending;
}

void LocalScheduler::printSchedules() const {
  Serial.printf("=== Jadwal NVS (rev=%lu, count=%u) ===\n",
                static_cast<unsigned long>(m_activeSet.revision),
                m_activeSet.count);
  if (m_activeSet.count == 0) {
    Serial.println(F("  (kosong)"));
    return;
  }
  for (uint8_t i = 0; i < m_activeSet.count; ++i) {
    const auto& s = m_activeSet.entries[i];
    Serial.printf("  ID=%u [%s] %02u:%02u | Durasi=%lus | Lahan=%u | Sumber=%s | Mask=0x%02X\n",
                  s.id, s.enabled ? "ON" : "OFF", s.hour, s.minute,
                  static_cast<unsigned long>(s.durationSeconds), s.valveId,
                  (s.pumpId == 2) ? "PUPUK" : "AIR", s.daysMask);
  }
}

void LocalScheduler::getNextScheduleString(char* outBuf, size_t len) const {
  if (m_activeSet.count == 0) {
    snprintf(outBuf, len, "NONE");
    return;
  }
  for (uint8_t i = 0; i < m_activeSet.count; ++i) {
    if (m_activeSet.entries[i].enabled) {
      snprintf(outBuf, len, "%02u:%02u (Lahan %u)", m_activeSet.entries[i].hour,
               m_activeSet.entries[i].minute, m_activeSet.entries[i].valveId);
      return;
    }
  }
  snprintf(outBuf, len, "NONE");
}

}  // namespace control
