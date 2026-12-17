#pragma once

#include <Arduino.h>

#include "config/config.h"

namespace storage {

struct WateringSchedule {
  uint16_t id;
  bool enabled;
  uint8_t hour;
  uint8_t minute;
  uint32_t durationSeconds;
  uint8_t daysMask;  // Bit 0 = Senin .. Bit 6 = Minggu (1..7 -> bit 0..6)
  uint8_t pumpId;    // 1 = Valve Air (relay4), 2 = Valve Pupuk (relay5)
  uint8_t valveId;   // 1..3 = Valve Lahan 1..3 (relay1..3)
};

struct ScheduleSet {
  uint8_t schemaVersion;
  uint32_t revision;
  uint8_t count;
  uint32_t crc32;
  WateringSchedule entries[config::kMaxSchedules];
};

struct LastTransaction {
  char messageId[64];
  uint32_t revision;
  char status[24];
  uint8_t storedCount;
};

class ScheduleStorage {
 public:
  bool init();
  bool load(ScheduleSet& outSet);
  bool saveAndVerify(const ScheduleSet& newSet);
  bool clearAll();

  bool hasLastTransaction(const char* messageId, LastTransaction& outTx);
  void saveLastTransaction(const LastTransaction& tx);

  // Double-execution prevention: store last executed date (YYYYMMDD) per schedule ID
  uint32_t getLastExecutedDate(uint16_t scheduleId);
  void setLastExecutedDate(uint16_t scheduleId, uint32_t yyyymmdd);

  static uint32_t computeCrc(const ScheduleSet& set);
  static bool validateScheduleEntry(const WateringSchedule& entry,
                                    const char*& errorCode,
                                    const char*& errorMessage);
  static bool validateScheduleSet(const ScheduleSet& set,
                                  const char*& errorCode,
                                  const char*& errorMessage);
};

}  // namespace storage
