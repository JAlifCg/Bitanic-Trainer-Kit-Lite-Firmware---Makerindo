#include "network/mqtt_client.h"

#include <ArduinoJson.h>
#include <PubSubClient.h>
#include <WiFi.h>

#include "config/config.h"
#include "control/irrigation.h"
#include "control/scheduler.h"
#include "hardware/gpio.h"
#include "hardware/pump.h"
#include "hardware/rtc.h"
#include "network/mqtt_topics.h"
#include "network/wifi_manager.h"
#include "tasks/core1_control.h"

namespace network::mqtt {

static WiFiClient s_wifiClient;
static PubSubClient s_mqttClient(s_wifiClient);
static uint32_t s_lastReconnectMs = 0;
static uint32_t s_lastTelemetryMs = 0;

static void handleScheduleUpdatePayload(const char* payload, unsigned int length) {
  JsonDocument doc;
  const DeserializationError err = deserializeJson(doc, payload, length);
  if (err) {
    publishScheduleAck("", 0, "REJECTED", 0, "INVALID_JSON", err.c_str());
    return;
  }

  const char* deviceId = doc["device_id"] | "";
  if (strcmp(deviceId, config::kDeviceId) != 0) {
    return;  // Not for this device
  }

  const char* messageId = doc["message_id"] | "";
  const uint32_t revision = doc["revision"] | 0;
  const uint8_t schemaVersion = doc["schema_version"] | 0;
  const char* action = doc["action"] | "";

  if (messageId[0] == '\0') {
    publishScheduleAck("", revision, "REJECTED", 0, "MISSING_MESSAGE_ID",
                       "message_id wajib diisi");
    return;
  }

  // Idempotency check
  storage::ScheduleStorage schedStorage;
  storage::LastTransaction lastTx{};
  if (schedStorage.hasLastTransaction(messageId, lastTx)) {
    publishScheduleAck(lastTx.messageId, lastTx.revision, lastTx.status,
                       lastTx.storedCount);
    return;
  }

  // Send RECEIVED ACK first
  publishScheduleAck(messageId, revision, "RECEIVED");

  if (schemaVersion != config::kScheduleSchemaVersion) {
    publishScheduleAck(messageId, revision, "REJECTED", 0,
                       "INVALID_SCHEMA_VERSION",
                       "schema_version tidak didukung");
    return;
  }

  if (strcmp(action, "replace_all") != 0) {
    publishScheduleAck(messageId, revision, "REJECTED", 0, "UNSUPPORTED_ACTION",
                       "action harus replace_all");
    return;
  }

  const uint32_t currentRev =
      control::localScheduler.getActiveScheduleSet().revision;
  if (revision < currentRev) {
    publishScheduleAck(messageId, revision, "REJECTED", 0, "STALE_REVISION",
                       "revision lebih rendah dari revision aktif");
    return;
  }

  JsonArray arr = doc["schedules"].as<JsonArray>();
  if (arr.isNull()) {
    publishScheduleAck(messageId, revision, "REJECTED", 0, "MISSING_SCHEDULES",
                       "schedules array tidak ditemukan");
    return;
  }

  if (arr.size() > config::kMaxSchedules) {
    publishScheduleAck(messageId, revision, "REJECTED", 0,
                       "MAX_SCHEDULES_EXCEEDED",
                       "jumlah jadwal melebihi batas");
    return;
  }

  storage::ScheduleSet newSet{};
  newSet.schemaVersion = schemaVersion;
  newSet.revision = revision;
  newSet.count = static_cast<uint8_t>(arr.size());

  uint8_t idx = 0;
  for (JsonObject item : arr) {
    storage::WateringSchedule& s = newSet.entries[idx++];
    s.id = item["schedule_id"] | 0;
    s.enabled = item["enabled"] | false;
    s.hour = item["hour"] | 255;
    s.minute = item["minute"] | 255;
    s.durationSeconds = item["duration_seconds"] | 0;
    s.pumpId = item["pump_id"] | 1;
    s.valveId = item["valve_id"] | 0;
    s.daysMask = 0;
    JsonArray days = item["days"].as<JsonArray>();
    for (JsonVariant d : days) {
      const int dayNum = d.as<int>();
      if (dayNum >= 1 && dayNum <= 7) {
        s.daysMask |= static_cast<uint8_t>(1U << (dayNum - 1));
      }
    }
  }

  const char* errorCode = nullptr;
  const char* errorMessage = nullptr;
  if (!storage::ScheduleStorage::validateScheduleSet(newSet, errorCode,
                                                     errorMessage)) {
    publishScheduleAck(messageId, revision, "REJECTED", 0, errorCode,
                       errorMessage);
    return;
  }

  // Forward validated schedule set to Core 1 controller via queue
  if (!tasks::core1::enqueueScheduleUpdate(newSet, messageId)) {
    publishScheduleAck(messageId, revision, "FAILED", 0, "QUEUE_FULL",
                       "antrean kontroler penuh");
  }
}

static void handleControlCommand(const char* topic, const char* payload,
                                 unsigned int length) {
  JsonDocument doc;
  if (deserializeJson(doc, payload, length)) {
    publishEvent("command_rejected", "invalid_json");
    return;
  }

  const char* deviceId = doc["device_id"] | "";
  if (strcmp(deviceId, config::kDeviceId) != 0) {
    return;
  }

  if (strcmp(topic, network::topics::kControlValve) == 0 ||
      strcmp(topic, network::topics::kControlPump) == 0) {
    const char* action = doc["action"] | "";
    if (strcmp(action, "stop") == 0) {
      tasks::core1::enqueueStopWatering();
      return;
    }
    const uint8_t landId = doc["valve_id"] | 0;
    const uint32_t duration = doc["duration_seconds"] | 0;
    const uint8_t pumpId = doc["pump_id"] | 1;
    const hw::pump::WaterSource src = (pumpId == 2)
                                          ? hw::pump::WaterSource::PUPUK
                                          : hw::pump::WaterSource::AIR;
    tasks::core1::enqueueStartWatering(landId, duration, src);
  }
}

static void onMqttMessage(char* topic, byte* payload, unsigned int length) {
  if (strcmp(topic, network::topics::kScheduleUpdate) == 0) {
    handleScheduleUpdatePayload(reinterpret_cast<const char*>(payload), length);
  } else if (strcmp(topic, network::topics::kScheduleRequest) == 0) {
    publishScheduleStatus();
  } else if (strcmp(topic, network::topics::kControlValve) == 0 ||
             strcmp(topic, network::topics::kControlPump) == 0 ||
             strcmp(topic, network::topics::kControlMode) == 0) {
    handleControlCommand(topic, reinterpret_cast<const char*>(payload), length);
  }
}

void init() {
  s_mqttClient.setServer(config::kMqttBrokerHost, config::kMqttBrokerPort);
  s_mqttClient.setBufferSize(2048);
  s_mqttClient.setCallback(onMqttMessage);
}

static void reconnect() {
  if (!network::wifi::isConnected()) {
    return;
  }
  const uint32_t nowMs = millis();
  if (static_cast<uint32_t>(nowMs - s_lastReconnectMs) <
      config::kMqttReconnectIntervalMs) {
    return;
  }
  s_lastReconnectMs = nowMs;

  bool ok = false;
  if (config::kMqttUsername[0] != '\0') {
    ok = s_mqttClient.connect(config::kDeviceId, config::kMqttUsername,
                              config::kMqttPassword);
  } else {
    ok = s_mqttClient.connect(config::kDeviceId);
  }

  if (ok) {
    Serial.println(F("[MQTT] Terhubung ke broker."));
    s_mqttClient.subscribe(network::topics::kScheduleUpdate, 1);
    s_mqttClient.subscribe(network::topics::kScheduleRequest, 1);
    s_mqttClient.subscribe(network::topics::kControlPump, 1);
    s_mqttClient.subscribe(network::topics::kControlValve, 1);
    s_mqttClient.subscribe(network::topics::kControlMode, 1);
    publishStatus();
    publishScheduleStatus();
  }
}

void update() {
  if (!network::wifi::isConnected()) {
    return;
  }
  if (!s_mqttClient.connected()) {
    reconnect();
    return;
  }
  s_mqttClient.loop();

  const uint32_t nowMs = millis();
  if (static_cast<uint32_t>(nowMs - s_lastTelemetryMs) >=
      config::kTelemetryIntervalMs) {
    s_lastTelemetryMs = nowMs;
    publishStatus();
  }
}

bool isConnected() {
  return s_mqttClient.connected();
}

void printStatus() {
  Serial.printf("MQTT: %s (broker=%s:%u)\n",
                isConnected() ? "CONNECTED" : "DISCONNECTED",
                config::kMqttBrokerHost, config::kMqttBrokerPort);
}

void publishStatus() {
  if (!s_mqttClient.connected()) {
    return;
  }
  JsonDocument doc;
  doc["device_id"] = config::kDeviceId;
  doc["connectivity"] = "online";
  doc["rtc_valid"] = hw::rtc::isTimeValid();
  doc["pump_state"] = hw::pump::isAnySourceActive();
  doc["active_source"] = hw::pump::sourceToString(hw::pump::getActiveSource());
  doc["active_valve"] = control::irrigationController.getActiveLand();
  doc["active_schedule_id"] =
      control::irrigationController.getActiveScheduleId();
  doc["controller_state"] = control::irrigationController.getStateString();
  JsonObject modes = doc["land_modes"].to<JsonObject>();
  modes["land_1"] = hw::gpio::isLandAutoMode(1) ? "auto" : "manual";
  modes["land_2"] = hw::gpio::isLandAutoMode(2) ? "auto" : "manual";
  modes["land_3"] = hw::gpio::isLandAutoMode(3) ? "auto" : "manual";

  char buf[512];
  serializeJson(doc, buf, sizeof(buf));
  s_mqttClient.publish(network::topics::kStatus, buf, true);
}

void publishScheduleStatus() {
  if (!s_mqttClient.connected()) {
    return;
  }
  const auto& set = control::localScheduler.getActiveScheduleSet();
  JsonDocument doc;
  doc["device_id"] = config::kDeviceId;
  doc["revision"] = set.revision;
  doc["schema_version"] = set.schemaVersion;
  doc["stored_schedule_count"] = set.count;
  doc["pending_apply"] = control::localScheduler.hasPendingUpdate();

  char buf[256];
  serializeJson(doc, buf, sizeof(buf));
  s_mqttClient.publish(network::topics::kScheduleStatus, buf, true);
}

void publishEvent(const char* eventName, const char* detail) {
  if (!s_mqttClient.connected()) {
    return;
  }
  JsonDocument doc;
  doc["device_id"] = config::kDeviceId;
  doc["event"] = eventName ? eventName : "";
  doc["detail"] = detail ? detail : "";

  char buf[256];
  serializeJson(doc, buf, sizeof(buf));
  s_mqttClient.publish(network::topics::kEvent, buf, false);
}

void publishScheduleAck(const char* messageId, uint32_t revision,
                        const char* status, uint8_t storedCount,
                        const char* errorCode, const char* message) {
  if (!s_mqttClient.connected()) {
    return;
  }
  JsonDocument doc;
  doc["message_id"] = messageId ? messageId : "";
  doc["device_id"] = config::kDeviceId;
  doc["revision"] = revision;
  doc["status"] = status ? status : "";
  if (strcmp(status, "COMMITTED") == 0) {
    doc["stored_schedule_count"] = storedCount;
  }
  if (errorCode != nullptr) {
    doc["error_code"] = errorCode;
  }
  if (message != nullptr) {
    doc["message"] = message;
  }

  char buf[384];
  serializeJson(doc, buf, sizeof(buf));
  s_mqttClient.publish(network::topics::kScheduleAck, buf, false);
}

}  // namespace network::mqtt
