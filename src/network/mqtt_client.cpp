#include "network/mqtt_client.h"

#include <ArduinoJson.h>
#include <PubSubClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <cstring>

#include "config/config.h"
#include "config/pins.h"
#include "control/irrigation.h"
#include "control/scheduler.h"
#include "hardware/gpio.h"
#include "hardware/pump.h"
#include "hardware/rtc.h"
#include "hardware/sensors_diag.h"
#include "network/mqtt_topics.h"
#include "network/wifi_manager.h"
#include "tasks/core1_control.h"

namespace network::mqtt {

namespace {

constexpr size_t kTopicBufSize = 96;

struct PendingCommandAck {
  char commandId[64];
  char relayKey[40];
  bool ok;
  bool state;
  char reason[48];
};

struct PendingScheduleAck {
  char messageId[64];
  uint32_t revision;
  char status[32];
  uint8_t storedCount;
  char errorCode[40];
  char message[96];
};

struct PendingEvent {
  char eventName[40];
  char detail[96];
};

static WiFiClient s_wifiClient;
static WiFiClientSecure s_wifiSecureClient;
static PubSubClient s_mqttClient(config::kMqttUseTls
                                     ? static_cast<Client&>(s_wifiSecureClient)
                                     : static_cast<Client&>(s_wifiClient));

static char s_topicStatus[kTopicBufSize] = {};
static char s_topicTelemetry[kTopicBufSize] = {};
static char s_topicCommand[kTopicBufSize] = {};
static char s_topicAck[kTopicBufSize] = {};
static char s_topicScheduleUpdate[kTopicBufSize] = {};
static char s_topicScheduleAck[kTopicBufSize] = {};
static char s_topicScheduleStatus[kTopicBufSize] = {};
static char s_topicScheduleRequest[kTopicBufSize] = {};
static char s_topicEvent[kTopicBufSize] = {};
static char s_lwtPayload[128] = {};

static uint32_t s_lastReconnectMs = 0;
static uint32_t s_lastStatusHeartbeatMs = 0;
static uint32_t s_lastTelemetryMs = 0;

static portMUX_TYPE s_flagMux = portMUX_INITIALIZER_UNLOCKED;
static bool s_statusDirty = false;
static bool s_scheduleStatusDirty = false;
static QueueHandle_t s_commandAckQueue = nullptr;
static QueueHandle_t s_scheduleAckQueue = nullptr;
static QueueHandle_t s_eventQueue = nullptr;

static void ensureQueuesInitialized() {
  if (s_commandAckQueue == nullptr) {
    s_commandAckQueue = xQueueCreate(8, sizeof(PendingCommandAck));
  }
  if (s_scheduleAckQueue == nullptr) {
    s_scheduleAckQueue = xQueueCreate(8, sizeof(PendingScheduleAck));
  }
  if (s_eventQueue == nullptr) {
    s_eventQueue = xQueueCreate(8, sizeof(PendingEvent));
  }
}

static void populateRelayAndSwitchState(JsonDocument& doc) {
  JsonObject modes = doc["drawer_switch_modes"].to<JsonObject>();
  modes["1"] = hw::gpio::isLandAutoMode(1) ? "auto" : "manual";
  modes["2"] = hw::gpio::isLandAutoMode(2) ? "auto" : "manual";
  modes["3"] = hw::gpio::isLandAutoMode(3) ? "auto" : "manual";

  const bool pumpWater = hw::gpio::getRelayState(4);       // relay5 (GPIO 3)
  const bool pumpFertilizer = hw::gpio::getRelayState(5);  // relay6 (GPIO 4)
  JsonObject relays = doc["relays_state"].to<JsonObject>();
  relays["irrigation_slot_1"] = hw::gpio::getRelayState(0);
  relays["irrigation_slot_2"] = hw::gpio::getRelayState(1);
  relays["irrigation_slot_3"] = hw::gpio::getRelayState(2);
  relays["irrigationPump"] = pumpWater || pumpFertilizer;
  relays["fertilizerPump"] = pumpFertilizer;
}

static void publishStatusNow() {
  if (!s_mqttClient.connected()) {
    return;
  }
  JsonDocument doc;
  doc["device_id"] = config::kDeviceId;
  doc["status"] = "online";
  doc["rtc_valid"] = hw::rtc::isTimeValid();
  doc["pump_state"] = hw::pump::isAnySourceActive();
  doc["active_source"] = hw::pump::sourceToString(hw::pump::getActiveSource());
  doc["active_valve"] = control::irrigationController.getActiveLand();
  doc["active_schedule_id"] =
      control::irrigationController.getActiveScheduleId();
  doc["controller_state"] = control::irrigationController.getStateString();
  populateRelayAndSwitchState(doc);

  char buf[768];
  serializeJson(doc, buf, sizeof(buf));
  s_mqttClient.publish(s_topicStatus, buf, true);
}

static void publishTelemetryNow() {
  if (!s_mqttClient.connected()) {
    return;
  }

  hw::diag::NpkReading npkReading = {};
  hw::diag::DhtReading dhtReading = {};
  hw::diag::UltrasonicReading ultrasonicReading = {};
  const bool hasNpk = hw::diag::readNpk(npkReading);
  const bool hasDht = hw::diag::readDht22(dhtReading);
  const bool hasUltrasonic = hw::diag::readUltrasonicsData(ultrasonicReading);

  if (!hasNpk && !hasDht && !hasUltrasonic) {
    return;
  }

  JsonDocument doc;
  doc["device_id"] = config::kDeviceId;

  if (hasNpk) {
    doc["humidity"] = npkReading.moisturePercent;
    doc["temperature"] = npkReading.temperatureC;
    doc["ec"] = npkReading.ecMicroSiemensCm;
    doc["ph"] = npkReading.ph;
    doc["nitrogen"] = npkReading.nitrogenMgKg;
    doc["phosphorus"] = npkReading.phosphorusMgKg;
    doc["potassium"] = npkReading.potassiumMgKg;
  }

  if (hasDht) {
    doc["air_temperature"] = dhtReading.airTemperatureC;
    doc["air_humidity"] = dhtReading.airHumidityPercent;
  }

  if (ultrasonicReading.waterValid) {
    doc["water_distance_cm"] =
        roundf(ultrasonicReading.waterDistanceCm * 10.0F) / 10.0F;
  }

  if (ultrasonicReading.fertilizerValid) {
    doc["fertilizer_distance_cm"] =
        roundf(ultrasonicReading.fertilizerDistanceCm * 10.0F) / 10.0F;
  }

  const uint8_t activeValve = control::irrigationController.getActiveLand();
  if (activeValve >= 1 && activeValve <= kLandValveCount) {
    doc["media_slot"] = activeValve;
  }

  char buf[640];
  serializeJson(doc, buf, sizeof(buf));
  const bool ok = s_mqttClient.publish(s_topicTelemetry, buf, false);
  Serial.printf("[MQTT] Publish telemetry (%s): %s\n", ok ? "OK" : "GAGAL",
                buf);
}

static void publishScheduleStatusNow() {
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
  s_mqttClient.publish(s_topicScheduleStatus, buf, true);
}

static void publishCommandAckNow(const PendingCommandAck& ack) {
  if (!s_mqttClient.connected()) {
    return;
  }
  JsonDocument doc;
  doc["command_id"] = ack.commandId;
  doc["device_id"] = config::kDeviceId;
  doc["relay_key"] = ack.relayKey;
  doc["ok"] = ack.ok;
  doc["state"] = ack.state;
  if (ack.reason[0] != '\0') {
    doc["reason"] = ack.reason;
  }
  populateRelayAndSwitchState(doc);

  char buf[640];
  serializeJson(doc, buf, sizeof(buf));
  const bool ok = s_mqttClient.publish(s_topicAck, buf, false);
  Serial.printf("[MQTT] Kirim ACK (%s): cmd=%s relay=%s ok=%d state=%d\n",
                ok ? "OK" : "GAGAL", ack.commandId, ack.relayKey, ack.ok,
                ack.state);
}

static void publishScheduleAckNow(const PendingScheduleAck& ack) {
  if (!s_mqttClient.connected()) {
    return;
  }
  JsonDocument doc;
  doc["message_id"] = ack.messageId;
  doc["device_id"] = config::kDeviceId;
  doc["revision"] = ack.revision;
  doc["status"] = ack.status;
  if (strcmp(ack.status, "COMMITTED") == 0) {
    doc["stored_schedule_count"] = ack.storedCount;
  }
  if (ack.errorCode[0] != '\0') {
    doc["error_code"] = ack.errorCode;
  }
  if (ack.message[0] != '\0') {
    doc["message"] = ack.message;
  }

  char buf[384];
  serializeJson(doc, buf, sizeof(buf));
  s_mqttClient.publish(s_topicScheduleAck, buf, false);
}

static void publishEventNow(const PendingEvent& ev) {
  if (!s_mqttClient.connected()) {
    return;
  }
  JsonDocument doc;
  doc["device_id"] = config::kDeviceId;
  doc["event"] = ev.eventName;
  doc["detail"] = ev.detail;

  char buf[256];
  serializeJson(doc, buf, sizeof(buf));
  s_mqttClient.publish(s_topicEvent, buf, false);
}

static uint8_t resolveLandIdFromCommand(JsonDocument& doc,
                                        const char* relayKey) {
  const uint8_t explicitSlot = doc["media_slot"] | (doc["valve_id"] | 0);
  if (explicitSlot >= 1 && explicitSlot <= kLandValveCount) {
    return explicitSlot;
  }
  if (relayKey == nullptr || relayKey[0] == '\0') {
    return 0;
  }
  if (strcmp(relayKey, "irrigation_slot_1") == 0 ||
      strcmp(relayKey, "1") == 0) {
    return 1;
  }
  if (strcmp(relayKey, "irrigation_slot_2") == 0 ||
      strcmp(relayKey, "2") == 0) {
    return 2;
  }
  if (strcmp(relayKey, "irrigation_slot_3") == 0 ||
      strcmp(relayKey, "3") == 0) {
    return 3;
  }
  return 0;
}

static void handleWebCommandPayload(const char* payload, unsigned int length) {
  JsonDocument doc;
  if (deserializeJson(doc, payload, length)) {
    enqueueEvent("command_rejected", "invalid_json");
    return;
  }

  const char* targetDeviceId = doc["device_id"] | "";
  if (targetDeviceId[0] != '\0' &&
      strcmp(targetDeviceId, config::kDeviceId) != 0) {
    return;
  }

  const char* commandId = doc["command_id"] | "";
  const char* relayKey = doc["relay_key"] | "";
  const char* action = doc["action"] | "";
  const uint8_t landId = resolveLandIdFromCommand(doc, relayKey);

  // Stop command via either state=false or action="stop"
  const bool isStopAction = (strcmp(action, "stop") == 0) ||
                            (doc["state"].is<bool>() && !doc["state"].as<bool>());

  if (isStopAction) {
    if (!tasks::core1::enqueueStopWatering(landId, commandId, relayKey) &&
        commandId[0] != '\0') {
      enqueueCommandAck(commandId, relayKey, false, true, "queue_full");
    }
    return;
  }

  const bool isStartState =
      (doc["state"].is<bool>() && doc["state"].as<bool>()) ||
      (strcmp(action, "start") == 0) || doc["valve_id"].is<int>();

  if (!isStartState) {
    if (commandId[0] != '\0') {
      enqueueCommandAck(commandId, relayKey, false, false, "unsupported_state");
    }
    return;
  }

  if (landId < 1 || landId > kLandValveCount) {
    if (commandId[0] != '\0') {
      enqueueCommandAck(commandId, relayKey, false, false, "invalid_slot");
    }
    return;
  }

  const uint32_t durationSec =
      doc["duration_sec"] | (doc["duration_seconds"] | 0);
  if (durationSec < config::kMinWateringDurationSec ||
      durationSec > config::kMaxWateringDurationSec) {
    if (commandId[0] != '\0') {
      enqueueCommandAck(commandId, relayKey, false, false, "invalid_duration");
    }
    return;
  }

  const uint8_t pumpId = doc["pump_id"] | 1;
  const hw::pump::WaterSource src = (pumpId == 2)
                                        ? hw::pump::WaterSource::PUPUK
                                        : hw::pump::WaterSource::AIR;

  if (!tasks::core1::enqueueStartWatering(landId, durationSec, src, commandId,
                                          relayKey) &&
      commandId[0] != '\0') {
    enqueueCommandAck(commandId, relayKey, false, false, "queue_full");
  }
}

static void handleScheduleUpdatePayload(const char* payload,
                                        unsigned int length) {
  JsonDocument doc;
  const DeserializationError err = deserializeJson(doc, payload, length);
  if (err) {
    enqueueScheduleAck("", 0, "REJECTED", 0, "INVALID_JSON", err.c_str());
    return;
  }

  const char* deviceId = doc["device_id"] | "";
  if (deviceId[0] != '\0' && strcmp(deviceId, config::kDeviceId) != 0) {
    return;
  }

  const char* messageId = doc["message_id"] | "";
  const uint32_t revision = doc["revision"] | 0;
  const uint8_t schemaVersion = doc["schema_version"] | 0;
  const char* action = doc["action"] | "";

  if (messageId[0] == '\0') {
    enqueueScheduleAck("", revision, "REJECTED", 0, "MISSING_MESSAGE_ID",
                       "message_id wajib diisi");
    return;
  }

  // Idempotency check
  storage::ScheduleStorage schedStorage;
  storage::LastTransaction lastTx{};
  if (schedStorage.hasLastTransaction(messageId, lastTx)) {
    enqueueScheduleAck(lastTx.messageId, lastTx.revision, lastTx.status,
                       lastTx.storedCount);
    return;
  }

  // Send RECEIVED ACK immediately before forwarding
  enqueueScheduleAck(messageId, revision, "RECEIVED");

  if (schemaVersion != config::kScheduleSchemaVersion) {
    enqueueScheduleAck(messageId, revision, "REJECTED", 0,
                       "INVALID_SCHEMA_VERSION",
                       "schema_version tidak didukung");
    return;
  }

  if (strcmp(action, "replace_all") != 0) {
    enqueueScheduleAck(messageId, revision, "REJECTED", 0, "UNSUPPORTED_ACTION",
                       "action harus replace_all");
    return;
  }

  const uint32_t currentRev =
      control::localScheduler.getActiveScheduleSet().revision;
  if (revision < currentRev) {
    enqueueScheduleAck(messageId, revision, "REJECTED", 0, "STALE_REVISION",
                       "revision lebih rendah dari revision aktif");
    return;
  }

  JsonArray arr = doc["schedules"].as<JsonArray>();
  if (arr.isNull()) {
    enqueueScheduleAck(messageId, revision, "REJECTED", 0, "MISSING_SCHEDULES",
                       "schedules array tidak ditemukan");
    return;
  }

  if (arr.size() > config::kMaxSchedules) {
    enqueueScheduleAck(messageId, revision, "REJECTED", 0,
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
    enqueueScheduleAck(messageId, revision, "REJECTED", 0, errorCode,
                       errorMessage);
    return;
  }

  if (!tasks::core1::enqueueScheduleUpdate(newSet, messageId)) {
    enqueueScheduleAck(messageId, revision, "FAILED", 0, "QUEUE_FULL",
                       "antrean kontroler penuh");
  }
}

static void onMqttMessage(char* topic, byte* payload, unsigned int length) {
  Serial.printf("[MQTT] Terima pesan [%s] (%u bytes)\n", topic, length);
  if (strcmp(topic, s_topicCommand) == 0) {
    handleWebCommandPayload(reinterpret_cast<const char*>(payload), length);
  } else if (strcmp(topic, s_topicScheduleUpdate) == 0) {
    handleScheduleUpdatePayload(reinterpret_cast<const char*>(payload), length);
  } else if (strcmp(topic, s_topicScheduleRequest) == 0) {
    requestScheduleStatusPublish();
  }
}

static void drainOutboundQueues() {
  if (!s_mqttClient.connected()) {
    return;
  }

  PendingCommandAck cmdAck{};
  while (s_commandAckQueue != nullptr &&
         xQueueReceive(s_commandAckQueue, &cmdAck, 0) == pdTRUE) {
    publishCommandAckNow(cmdAck);
  }

  PendingScheduleAck schedAck{};
  while (s_scheduleAckQueue != nullptr &&
         xQueueReceive(s_scheduleAckQueue, &schedAck, 0) == pdTRUE) {
    publishScheduleAckNow(schedAck);
  }

  PendingEvent ev{};
  while (s_eventQueue != nullptr &&
         xQueueReceive(s_eventQueue, &ev, 0) == pdTRUE) {
    publishEventNow(ev);
  }

  bool publishStatus = false;
  bool publishSchedStatus = false;
  portENTER_CRITICAL(&s_flagMux);
  publishStatus = s_statusDirty;
  s_statusDirty = false;
  publishSchedStatus = s_scheduleStatusDirty;
  s_scheduleStatusDirty = false;
  portEXIT_CRITICAL(&s_flagMux);

  if (publishStatus) {
    publishStatusNow();
    s_lastStatusHeartbeatMs = millis();
  }
  if (publishSchedStatus) {
    publishScheduleStatusNow();
  }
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
                              config::kMqttPassword, s_topicStatus, 1, true,
                              s_lwtPayload);
  } else {
    ok = s_mqttClient.connect(config::kDeviceId, s_topicStatus, 1, true,
                              s_lwtPayload);
  }

  if (ok) {
    Serial.printf("[MQTT] Terhubung ke broker (%s:%u) sebagai unit '%s'.\n",
                  config::kMqttBrokerHost, config::kMqttBrokerPort,
                  config::kDeviceId);
    s_mqttClient.subscribe(s_topicCommand, 1);
    s_mqttClient.subscribe(s_topicScheduleUpdate, 1);
    s_mqttClient.subscribe(s_topicScheduleRequest, 1);

    publishStatusNow();
    publishScheduleStatusNow();
    s_lastStatusHeartbeatMs = nowMs;
  }
}

}  // namespace

void init() {
  ensureQueuesInitialized();

  network::topics::buildUnitTopic(s_topicStatus, sizeof(s_topicStatus),
                                  "status");
  network::topics::buildUnitTopic(s_topicTelemetry, sizeof(s_topicTelemetry),
                                  "telemetry");
  network::topics::buildUnitTopic(s_topicCommand, sizeof(s_topicCommand),
                                  "command");
  network::topics::buildUnitTopic(s_topicAck, sizeof(s_topicAck), "ack");
  network::topics::buildUnitTopic(s_topicScheduleUpdate,
                                  sizeof(s_topicScheduleUpdate),
                                  "schedule/update");
  network::topics::buildUnitTopic(s_topicScheduleAck,
                                  sizeof(s_topicScheduleAck), "schedule/ack");
  network::topics::buildUnitTopic(s_topicScheduleStatus,
                                  sizeof(s_topicScheduleStatus),
                                  "schedule/status");
  network::topics::buildUnitTopic(s_topicScheduleRequest,
                                  sizeof(s_topicScheduleRequest),
                                  "schedule/request");
  network::topics::buildUnitTopic(s_topicEvent, sizeof(s_topicEvent), "event");

  snprintf(s_lwtPayload, sizeof(s_lwtPayload),
           "{\"device_id\":\"%s\",\"status\":\"offline\"}", config::kDeviceId);

  if (config::kMqttUseTls) {
    s_wifiSecureClient.setInsecure();
  }
  s_mqttClient.setServer(config::kMqttBrokerHost, config::kMqttBrokerPort);
  s_mqttClient.setBufferSize(2048);
  s_mqttClient.setCallback(onMqttMessage);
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
  drainOutboundQueues();

  const uint32_t nowMs = millis();
  if (static_cast<uint32_t>(nowMs - s_lastStatusHeartbeatMs) >=
      config::kStatusHeartbeatMs) {
    s_lastStatusHeartbeatMs = nowMs;
    publishStatusNow();
  }

  if (static_cast<uint32_t>(nowMs - s_lastTelemetryMs) >=
      config::kTelemetryIntervalMs) {
    s_lastTelemetryMs = nowMs;
    publishTelemetryNow();
  }
}

bool isConnected() {
  return s_mqttClient.connected();
}

void printStatus() {
  Serial.printf("MQTT: %s (broker=%s:%u, topic=%s)\n",
                isConnected() ? "CONNECTED" : "DISCONNECTED",
                config::kMqttBrokerHost, config::kMqttBrokerPort,
                s_topicStatus);
}

void requestStatusPublish() {
  portENTER_CRITICAL(&s_flagMux);
  s_statusDirty = true;
  portEXIT_CRITICAL(&s_flagMux);
}

void requestScheduleStatusPublish() {
  portENTER_CRITICAL(&s_flagMux);
  s_scheduleStatusDirty = true;
  portEXIT_CRITICAL(&s_flagMux);
}

void enqueueCommandAck(const char* commandId, const char* relayKey, bool ok,
                       bool state, const char* reason) {
  ensureQueuesInitialized();
  if (s_commandAckQueue == nullptr) {
    return;
  }
  PendingCommandAck ack{};
  snprintf(ack.commandId, sizeof(ack.commandId), "%s",
           commandId ? commandId : "");
  snprintf(ack.relayKey, sizeof(ack.relayKey), "%s", relayKey ? relayKey : "");
  ack.ok = ok;
  ack.state = state;
  snprintf(ack.reason, sizeof(ack.reason), "%s", reason ? reason : "");
  xQueueSend(s_commandAckQueue, &ack, 0);
}

void enqueueScheduleAck(const char* messageId, uint32_t revision,
                        const char* status, uint8_t storedCount,
                        const char* errorCode, const char* message) {
  ensureQueuesInitialized();
  if (s_scheduleAckQueue == nullptr) {
    return;
  }
  PendingScheduleAck ack{};
  snprintf(ack.messageId, sizeof(ack.messageId), "%s",
           messageId ? messageId : "");
  ack.revision = revision;
  snprintf(ack.status, sizeof(ack.status), "%s", status ? status : "");
  ack.storedCount = storedCount;
  snprintf(ack.errorCode, sizeof(ack.errorCode), "%s",
           errorCode ? errorCode : "");
  snprintf(ack.message, sizeof(ack.message), "%s", message ? message : "");
  xQueueSend(s_scheduleAckQueue, &ack, 0);
}

void enqueueEvent(const char* eventName, const char* detail) {
  ensureQueuesInitialized();
  if (s_eventQueue == nullptr) {
    return;
  }
  PendingEvent ev{};
  snprintf(ev.eventName, sizeof(ev.eventName), "%s",
           eventName ? eventName : "");
  snprintf(ev.detail, sizeof(ev.detail), "%s", detail ? detail : "");
  xQueueSend(s_eventQueue, &ev, 0);
}

}  // namespace network::mqtt
