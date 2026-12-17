#pragma once

#include <Arduino.h>

#include "storage/schedule_storage.h"

namespace control {

class LocalScheduler {
 public:
  void init();
  void update();

  bool stagePendingScheduleSet(const storage::ScheduleSet& newSet,
                               const char* messageId);
  bool applyScheduleSetNow(const storage::ScheduleSet& newSet);

  const storage::ScheduleSet& getActiveScheduleSet() const;
  bool hasPendingUpdate() const;
  void printSchedules() const;
  void getNextScheduleString(char* outBuf, size_t len) const;

 private:
  storage::ScheduleStorage m_storage;
  storage::ScheduleSet m_activeSet{};
  bool m_hasPending = false;
  storage::ScheduleSet m_pendingSet{};
  char m_pendingMessageId[64] = {};
  uint32_t m_lastCheckMs = 0;

  void checkPendingApply();
  void evaluateSchedules();
};

extern LocalScheduler localScheduler;

}  // namespace control
