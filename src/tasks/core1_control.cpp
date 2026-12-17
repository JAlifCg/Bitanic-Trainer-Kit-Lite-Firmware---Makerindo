#include "tasks/core1_control.h"

#include "config/config.h"
#include "config/pins.h"
#include "control/irrigation.h"
#include "control/scheduler.h"
#include "hardware/gpio.h"
#include "network/mqtt_client.h"

namespace tasks::core1 {

enum class CommandType : uint8_t {
  START_WATERING = 1,
  STOP_WATERING = 2,
  EMERGENCY_STOP = 3,
  TOGGLE_RELAY = 4,
  UPDATE_SCHEDULE = 5
};

struct ControlCommand {
  CommandType type;
  uint8_t landId;
  uint8_t relayIndex;
  uint32_t durationSeconds;
  hw::pump::WaterSource source;
  storage::ScheduleSet scheduleSet;
  char messageId[64];
};

static QueueHandle_t s_cmdQueue = nullptr;
static TaskHandle_t s_taskHandle = nullptr;

static void processCommand(const ControlCommand& cmd) {
  switch (cmd.type) {
    case CommandType::START_WATERING:
      control::irrigationController.triggerWatering(cmd.landId,
                                                    cmd.durationSeconds,
                                                    cmd.source, 0);
      break;

    case CommandType::STOP_WATERING:
      control::irrigationController.stopWatering();
      break;

    case CommandType::EMERGENCY_STOP:
      control::irrigationController.emergencyStop("Perintah stop darurat");
      break;

    case CommandType::TOGGLE_RELAY:
      if (!control::irrigationController.isIdle()) {
        Serial.println(F("[CTRL] Tolak toggle relay: penyiraman sedang aktif."));
        break;
      }
      if (cmd.relayIndex < kRelayCount) {
        const bool next = !hw::gpio::getRelayState(cmd.relayIndex);
        hw::gpio::setRelay(cmd.relayIndex, next);
        Serial.printf("Relay %u (GPIO%u): %s\n", cmd.relayIndex + 1,
                      relayPins[cmd.relayIndex], next ? "ON" : "OFF");
      }
      break;

    case CommandType::UPDATE_SCHEDULE: {
      storage::ScheduleStorage storage;
      storage::LastTransaction tx{};
      snprintf(tx.messageId, sizeof(tx.messageId), "%s", cmd.messageId);
      tx.revision = cmd.scheduleSet.revision;
      tx.storedCount = cmd.scheduleSet.count;

      if (control::localScheduler.stagePendingScheduleSet(cmd.scheduleSet,
                                                          cmd.messageId)) {
        const char* statusStr =
            control::localScheduler.hasPendingUpdate()
                ? "STORED_PENDING_APPLY"
                : "COMMITTED";
        snprintf(tx.status, sizeof(tx.status), "%s", statusStr);
        storage.saveLastTransaction(tx);
        network::mqtt::publishScheduleAck(cmd.messageId, cmd.scheduleSet.revision,
                                          statusStr, cmd.scheduleSet.count);
        network::mqtt::publishScheduleStatus();
      } else {
        snprintf(tx.status, sizeof(tx.status), "FAILED");
        storage.saveLastTransaction(tx);
        network::mqtt::publishScheduleAck(cmd.messageId, cmd.scheduleSet.revision,
                                          "FAILED", 0, "NVS_WRITE_ERROR",
                                          "Gagal menyimpan/verifikasi NVS");
      }
      break;
    }
  }
}

static void controlTaskLoop(void* param) {
  (void)param;
  ControlCommand cmd{};
  for (;;) {
    while (xQueueReceive(s_cmdQueue, &cmd, 0) == pdTRUE) {
      processCommand(cmd);
    }

    control::irrigationController.update();
    control::localScheduler.update();

    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

void startTask() {
  if (s_cmdQueue == nullptr) {
    s_cmdQueue = xQueueCreate(8, sizeof(ControlCommand));
  }
  xTaskCreatePinnedToCore(controlTaskLoop, "Core1Control",
                          config::kControlTaskStackSize, nullptr,
                          config::kControlTaskPriority, &s_taskHandle,
                          config::kControlCore);
}

bool enqueueStartWatering(uint8_t landId, uint32_t durationSeconds,
                          hw::pump::WaterSource source) {
  if (s_cmdQueue == nullptr) {
    return false;
  }
  ControlCommand cmd{};
  cmd.type = CommandType::START_WATERING;
  cmd.landId = landId;
  cmd.durationSeconds = durationSeconds;
  cmd.source = source;
  return xQueueSend(s_cmdQueue, &cmd, pdMS_TO_TICKS(50)) == pdTRUE;
}

bool enqueueStopWatering() {
  if (s_cmdQueue == nullptr) {
    return false;
  }
  ControlCommand cmd{};
  cmd.type = CommandType::STOP_WATERING;
  return xQueueSend(s_cmdQueue, &cmd, pdMS_TO_TICKS(50)) == pdTRUE;
}

bool enqueueEmergencyStop() {
  if (s_cmdQueue == nullptr) {
    return false;
  }
  ControlCommand cmd{};
  cmd.type = CommandType::EMERGENCY_STOP;
  return xQueueSend(s_cmdQueue, &cmd, pdMS_TO_TICKS(50)) == pdTRUE;
}

bool enqueueRelayToggle(uint8_t relayIndex) {
  if (s_cmdQueue == nullptr) {
    return false;
  }
  ControlCommand cmd{};
  cmd.type = CommandType::TOGGLE_RELAY;
  cmd.relayIndex = relayIndex;
  return xQueueSend(s_cmdQueue, &cmd, pdMS_TO_TICKS(50)) == pdTRUE;
}

bool enqueueScheduleUpdate(const storage::ScheduleSet& newSet,
                           const char* messageId) {
  if (s_cmdQueue == nullptr) {
    return false;
  }
  ControlCommand cmd{};
  cmd.type = CommandType::UPDATE_SCHEDULE;
  cmd.scheduleSet = newSet;
  snprintf(cmd.messageId, sizeof(cmd.messageId), "%s",
           messageId ? messageId : "");
  return xQueueSend(s_cmdQueue, &cmd, pdMS_TO_TICKS(50)) == pdTRUE;
}

}  // namespace tasks::core1
