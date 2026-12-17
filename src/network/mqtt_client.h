#pragma once

#include <Arduino.h>

namespace network::mqtt {

void init();
void update();
bool isConnected();
void printStatus();
void publishStatus();
void publishScheduleStatus();
void publishEvent(const char* eventName, const char* detail);
void publishScheduleAck(const char* messageId, uint32_t revision,
                        const char* status, uint8_t storedCount = 0,
                        const char* errorCode = nullptr,
                        const char* message = nullptr);

}  // namespace network::mqtt
