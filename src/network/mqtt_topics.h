#pragma once

namespace network::topics {

// Status, Telemetry & Events (Device -> Broker)
constexpr const char* kStatus = "plant/status";
constexpr const char* kTelemetry = "plant/telemetry";
constexpr const char* kEvent = "plant/event";

// Schedule Handshake (Section 8.1.1 & 8.5)
constexpr const char* kScheduleUpdate = "plant/schedule/update";    // Subscribe
constexpr const char* kScheduleAck = "plant/schedule/ack";          // Publish
constexpr const char* kScheduleStatus = "plant/schedule/status";    // Publish
constexpr const char* kScheduleRequest = "plant/schedule/request";  // Subscribe

// Manual Control (Web -> Device)
constexpr const char* kControlPump = "plant/control/pump";
constexpr const char* kControlValve = "plant/control/valve";
constexpr const char* kControlMode = "plant/control/mode";

}  // namespace network::topics
