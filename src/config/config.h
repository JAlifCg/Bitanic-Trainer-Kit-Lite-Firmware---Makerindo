#pragma once

#include <Arduino.h>

namespace config {

// Device Identity (SAMAKAN persis dengan serial_number / code unit di Web LMS Bitanic)
constexpr const char* kDeviceId = "ESP32S3_001";
constexpr const char* kFirmwareVersion = "1.3.0";

// Relay Logic (verified Active-HIGH from reference main.cpp & PC817+BC547 schematic)
constexpr uint8_t kRelayActiveLevel = HIGH;
constexpr uint8_t kRelayInactiveLevel = LOW;

// Irrigation Interlock & Safety Limits
constexpr uint32_t kInterlockDelayMs = 1000UL;        // 1 second between land valve & pump/source valve
constexpr uint32_t kSwitchDebounceMs = 50UL;          // Debounce for Auto/Non-Auto selector inputs
constexpr uint32_t kMinWateringDurationSec = 1UL;
constexpr uint32_t kMaxWateringDurationSec = 1800UL;  // 30 minutes safety cap

// Timezone (UTC+7)
constexpr long kUtcOffsetSeconds = 7L * 3600L;

// MakerindoWiFiManager
constexpr const char* kWifiApName = "Bitanic-Smart-Irrigation";
constexpr const char* kWifiApPassword = "";           // Kosong = AP terbuka, atau isi 8..63 karakter
constexpr const char* kWifiPrefsNamespace = "wifi-config";
constexpr uint32_t kWifiConnectTimeoutMs = 20000UL;

// MQTT Broker (sesuaikan kredensial unit di /etc/mosquitto/passwd sebelum upload ke ESP32)
constexpr const char* kMqttTopicPrefix = "bitanic";
constexpr const char* kMqttBrokerHost = "lms.bitanic.id";
constexpr uint16_t kMqttBrokerPort = 8883;
constexpr bool kMqttUseTls = true;
constexpr const char* kMqttUsername = "";
constexpr const char* kMqttPassword = "";
constexpr uint32_t kMqttReconnectIntervalMs = 5000UL;
constexpr uint32_t kStatusHeartbeatMs = 15000UL;
constexpr uint32_t kTelemetryIntervalMs = 10000UL;

// Schedule Storage (NVS)
constexpr uint8_t kScheduleSchemaVersion = 1;
constexpr size_t kMaxSchedules = 16;

// Optional Diagnostic Peripherals
constexpr uint32_t kGpsUartBaud = 9600;
constexpr uint32_t kNpkUartBaud = 4800;
constexpr uint8_t kNpkSlaveAddress = 1;
constexpr uint16_t kNpkRegisterStart = 0x0000;
constexpr uint16_t kNpkRegisterCount = 7;
constexpr uint32_t kNpkResponseTimeoutMs = 700;

// FreeRTOS Task Settings (ESP32-S3 Dual-Core)
constexpr uint32_t kControlTaskStackSize = 6144;
constexpr uint32_t kNetworkTaskStackSize = 8192;
constexpr UBaseType_t kControlTaskPriority = 3;
constexpr UBaseType_t kNetworkTaskPriority = 2;
constexpr BaseType_t kControlCore = 1;  // Core 1: Local RTC, Scheduler, Irrigation
constexpr BaseType_t kNetworkCore = 0;  // Core 0: WiFi, MQTT

}  // namespace config
