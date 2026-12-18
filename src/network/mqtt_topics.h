#pragma once

#include <Arduino.h>
#include <cstdio>

#include "config/config.h"

namespace network::topics {

// Channel suffixes matching Bitanic LMS MqttTopicParser:
//   {prefix}/units/{serial_number}/{channel}
inline void buildUnitTopic(char* out, size_t outLen, const char* channel) {
  snprintf(out, outLen, "%s/units/%s/%s", config::kMqttTopicPrefix,
           config::kDeviceId, channel);
}

}  // namespace network::topics
