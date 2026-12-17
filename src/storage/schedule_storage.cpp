#include "storage/schedule_storage.h"

#include <Preferences.h>

#include "config/pins.h"

namespace storage {

static constexpr const char* kNvsNamespace = "irrig_sched";
static constexpr const char* kKeyActiveSlot = "active_slot";
static constexpr const char* kKeySlotA = "slot_a";
static constexpr const char* kKeySlotB = "slot_b";
static constexpr const char* kKeyLastTx = "last_tx";
static constexpr const char* kExecNamespace = "irrig_exec";

static uint32_t crc32Update(uint32_t crc, const uint8_t* data, size_t len) {
  crc = ~crc;
  for (size_t i = 0; i < len; ++i) {
    crc ^= data[i];
    for (uint8_t b = 0; b < 8; ++b) {
      crc = (crc & 1) ? ((crc >> 1) ^ 0xEDB88320UL) : (crc >> 1);
    }
  }
  return ~crc;
}

uint32_t ScheduleStorage::computeCrc(const ScheduleSet& set) {
  uint32_t crc = 0;
  crc = crc32Update(crc, reinterpret_cast<const uint8_t*>(&set.schemaVersion),
                    sizeof(set.schemaVersion));
  crc = crc32Update(crc, reinterpret_cast<const uint8_t*>(&set.revision),
                    sizeof(set.revision));
  crc = crc32Update(crc, reinterpret_cast<const uint8_t*>(&set.count),
                    sizeof(set.count));
  if (set.count > 0 && set.count <= config::kMaxSchedules) {
    crc = crc32Update(crc, reinterpret_cast<const uint8_t*>(set.entries),
                      set.count * sizeof(WateringSchedule));
  }
  return crc;
}

bool ScheduleStorage::validateScheduleEntry(const WateringSchedule& entry,
                                            const char*& errorCode,
                                            const char*& errorMessage) {
  if (entry.id == 0) {
    errorCode = "INVALID_SCHEDULE_ID";
    errorMessage = "schedule_id harus > 0";
    return false;
  }
  if (entry.hour > 23 || entry.minute > 59) {
    errorCode = "INVALID_TIME";
    errorMessage = "hour (0-23) atau minute (0-59) tidak valid";
    return false;
  }
  if (entry.durationSeconds < config::kMinWateringDurationSec ||
      entry.durationSeconds > config::kMaxWateringDurationSec) {
    errorCode = "INVALID_DURATION";
    errorMessage = "duration_seconds melebihi batas keselamatan";
    return false;
  }
  if ((entry.daysMask & 0x7F) == 0) {
    errorCode = "INVALID_DAYS";
    errorMessage = "days tidak boleh kosong";
    return false;
  }
  if (entry.pumpId < 1 || entry.pumpId > 2) {
    errorCode = "INVALID_PUMP_ID";
    errorMessage = "pump_id harus 1 (AIR) atau 2 (PUPUK)";
    return false;
  }
  if (entry.valveId < 1 || entry.valveId > kLandValveCount) {
    errorCode = "INVALID_VALVE_ID";
    errorMessage = "valve_id harus bernilai 1 sampai 3";
    return false;
  }
  return true;
}

bool ScheduleStorage::validateScheduleSet(const ScheduleSet& set,
                                          const char*& errorCode,
                                          const char*& errorMessage) {
  if (set.schemaVersion != config::kScheduleSchemaVersion) {
    errorCode = "INVALID_SCHEMA_VERSION";
    errorMessage = "schema_version tidak didukung";
    return false;
  }
  if (set.count > config::kMaxSchedules) {
    errorCode = "MAX_SCHEDULES_EXCEEDED";
    errorMessage = "jumlah jadwal melebihi kapasitas";
    return false;
  }

  for (uint8_t i = 0; i < set.count; ++i) {
    if (!validateScheduleEntry(set.entries[i], errorCode, errorMessage)) {
      return false;
    }
    for (uint8_t j = i + 1; j < set.count; ++j) {
      if (set.entries[i].id == set.entries[j].id) {
        errorCode = "DUPLICATE_SCHEDULE_ID";
        errorMessage = "terdapat schedule_id duplikat";
        return false;
      }
      if (set.entries[i].enabled && set.entries[j].enabled &&
          set.entries[i].hour == set.entries[j].hour &&
          set.entries[i].minute == set.entries[j].minute &&
          (set.entries[i].daysMask & set.entries[j].daysMask) != 0) {
        errorCode = "SCHEDULE_TIME_CONFLICT";
        errorMessage = "dua jadwal aktif memiliki waktu mulai yang sama";
        return false;
      }
    }
  }
  return true;
}

bool ScheduleStorage::init() {
  Preferences prefs;
  if (!prefs.begin(kNvsNamespace, false)) {
    Serial.println(F("[NVS] Gagal membuka namespace jadwal."));
    return false;
  }
  if (!prefs.isKey(kKeyActiveSlot)) {
    ScheduleSet empty{};
    empty.schemaVersion = config::kScheduleSchemaVersion;
    empty.revision = 0;
    empty.count = 0;
    empty.crc32 = computeCrc(empty);
    prefs.putBytes(kKeySlotA, &empty, sizeof(empty));
    prefs.putUChar(kKeyActiveSlot, 0);
  }
  prefs.end();
  return true;
}

bool ScheduleStorage::load(ScheduleSet& outSet) {
  Preferences prefs;
  if (!prefs.begin(kNvsNamespace, true)) {
    return false;
  }
  const uint8_t activeSlot = prefs.getUChar(kKeyActiveSlot, 0);
  const char* key = (activeSlot == 0) ? kKeySlotA : kKeySlotB;
  const size_t readLen = prefs.getBytes(key, &outSet, sizeof(ScheduleSet));
  prefs.end();

  if (readLen != sizeof(ScheduleSet)) {
    return false;
  }
  if (outSet.schemaVersion != config::kScheduleSchemaVersion ||
      outSet.count > config::kMaxSchedules) {
    return false;
  }
  if (outSet.crc32 != computeCrc(outSet)) {
    Serial.println(F("[NVS] Checksum jadwal tidak valid!"));
    return false;
  }
  return true;
}

bool ScheduleStorage::saveAndVerify(const ScheduleSet& newSet) {
  ScheduleSet toWrite = newSet;
  toWrite.schemaVersion = config::kScheduleSchemaVersion;
  toWrite.crc32 = computeCrc(toWrite);

  Preferences prefs;
  if (!prefs.begin(kNvsNamespace, false)) {
    return false;
  }

  const uint8_t currentSlot = prefs.getUChar(kKeyActiveSlot, 0);
  const uint8_t nextSlot = (currentSlot == 0) ? 1 : 0;
  const char* nextKey = (nextSlot == 0) ? kKeySlotA : kKeySlotB;

  // Write to inactive slot first (atomic-safe)
  const size_t written = prefs.putBytes(nextKey, &toWrite, sizeof(ScheduleSet));
  if (written != sizeof(ScheduleSet)) {
    prefs.end();
    return false;
  }

  // Read back and verify before committing active slot pointer
  ScheduleSet readback{};
  const size_t readLen = prefs.getBytes(nextKey, &readback, sizeof(ScheduleSet));
  if (readLen != sizeof(ScheduleSet) ||
      readback.crc32 != toWrite.crc32 ||
      readback.revision != toWrite.revision ||
      readback.count != toWrite.count) {
    prefs.end();
    return false;
  }

  // Commit active slot pointer
  prefs.putUChar(kKeyActiveSlot, nextSlot);
  prefs.end();
  return true;
}

bool ScheduleStorage::clearAll() {
  ScheduleSet empty{};
  empty.schemaVersion = config::kScheduleSchemaVersion;
  empty.revision = 0;
  empty.count = 0;
  return saveAndVerify(empty);
}

bool ScheduleStorage::hasLastTransaction(const char* messageId,
                                         LastTransaction& outTx) {
  if (messageId == nullptr || messageId[0] == '\0') {
    return false;
  }
  Preferences prefs;
  if (!prefs.begin(kNvsNamespace, true)) {
    return false;
  }
  const size_t len = prefs.getBytes(kKeyLastTx, &outTx, sizeof(LastTransaction));
  prefs.end();
  if (len != sizeof(LastTransaction)) {
    return false;
  }
  return strncmp(outTx.messageId, messageId, sizeof(outTx.messageId)) == 0;
}

void ScheduleStorage::saveLastTransaction(const LastTransaction& tx) {
  Preferences prefs;
  if (!prefs.begin(kNvsNamespace, false)) {
    return;
  }
  prefs.putBytes(kKeyLastTx, &tx, sizeof(LastTransaction));
  prefs.end();
}

uint32_t ScheduleStorage::getLastExecutedDate(uint16_t scheduleId) {
  Preferences prefs;
  if (!prefs.begin(kExecNamespace, true)) {
    return 0;
  }
  char key[16];
  snprintf(key, sizeof(key), "s_%u", scheduleId);
  const uint32_t val = prefs.getULong(key, 0);
  prefs.end();
  return val;
}

void ScheduleStorage::setLastExecutedDate(uint16_t scheduleId, uint32_t yyyymmdd) {
  Preferences prefs;
  if (!prefs.begin(kExecNamespace, false)) {
    return;
  }
  char key[16];
  snprintf(key, sizeof(key), "s_%u", scheduleId);
  prefs.putULong(key, yyyymmdd);
  prefs.end();
}

}  // namespace storage
