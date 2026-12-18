#pragma once

#include <Arduino.h>

namespace network::mqtt {

void init();
void update();
bool isConnected();
void printStatus();

// Thread-safe outbound requests (safe to call from Core 1)
void requestStatusPublish();
void requestScheduleStatusPublish();
void enqueueCommandAck(const char* commandId, const char* relayKey, bool ok,
                       bool state, const char* reason = nullptr);
void enqueueScheduleAck(const char* messageId, uint32_t revision,
                        const char* status, uint8_t storedCount = 0,
                        const char* errorCode = nullptr,
                        const char* message = nullptr);
void enqueueEvent(const char* eventName, const char* detail);

}  // namespace network::mqtt
