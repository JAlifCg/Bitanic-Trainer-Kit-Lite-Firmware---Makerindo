#pragma once

#include <Arduino.h>

namespace config {

// Device Identity (SAMAKAN persis dengan serial_number / code unit di Web LMS Bitanic)
constexpr const char* kDeviceId = "BTK-LMS-V2-002";  // Format: BTK-LMS-V2-XXXX (4 digit unik per unit)
constexpr const char* kFirmwareVersion = "1.3.0";

// Relay Logic per channel (true = Active-HIGH, false = Active-LOW)
// Index: [0]=Relay 1, [1]=Relay 2, [2]=Relay 3, [3]=Relay 4, [4]=Relay 5, [5]=Relay 6
constexpr bool kRelayActiveHigh[6] = {
    true,   // Relay 1 (GPIO 13, Valve Lahan 1)
    true,   // Relay 2 (GPIO 12, Valve Lahan 2)
    true,   // Relay 3 (GPIO 11, Valve Lahan 3)
    true,   // Relay 4 (GPIO 10, Idle / Unused)
    false,  // Relay 5 (GPIO 3,  Valve Air + Pompa)
    false   // Relay 6 (GPIO 4,  Valve Pupuk + Pompa)
};

// Irrigation Interlock & Safety Limits
constexpr uint32_t kInterlockDelayMs = 1000UL;        // 1 second between land valve & pump/source valve
constexpr uint32_t kSwitchDebounceMs = 50UL;          // Debounce for Auto/Non-Auto selector inputs
constexpr uint32_t kMinWateringDurationSec = 1UL;
constexpr uint32_t kMaxWateringDurationSec = 1800UL;  // 30 minutes safety cap

// Timezone (UTC+7)
constexpr long kUtcOffsetSeconds = 7L * 3600L;

// MakerindoWiFiManager
constexpr const char* kWifiApName = "Trainer-Kit-BTK-LMS-V2-002";
constexpr const char* kWifiApPassword = "123456789!";           // Kosong = AP terbuka, atau isi 8..63 karakter
constexpr const char* kWifiPrefsNamespace = "wifi-config";
constexpr uint32_t kWifiConnectTimeoutMs = 20000UL;

// MQTT Broker (sesuaikan kredensial unit di /etc/mosquitto/passwd sebelum upload ke ESP32)
constexpr const char* kMqttTopicPrefix = "bitanic";
constexpr const char* kMqttBrokerHost = "lms.bitanic.id";
constexpr uint16_t kMqttBrokerPort = 8883;
constexpr bool kMqttUseTls = true;
constexpr const char* kMqttUsername = "bitanic_device";
constexpr const char* kMqttPassword = "GKKJ30YDmgCRo2BeTfQ3";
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
