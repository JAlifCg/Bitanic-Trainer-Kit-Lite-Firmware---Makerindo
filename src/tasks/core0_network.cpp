#include "tasks/core0_network.h"

#include <Arduino.h>

#include "config/config.h"
#include "network/mqtt_client.h"
#include "network/wifi_manager.h"

namespace tasks::core0 {

static TaskHandle_t s_taskHandle = nullptr;

static void networkTaskLoop(void* param) {
  (void)param;
  network::wifi::connectSaved();

  for (;;) {
    network::wifi::update();
    network::mqtt::update();
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

void startTask() {
  xTaskCreatePinnedToCore(networkTaskLoop, "Core0Network",
                          config::kNetworkTaskStackSize, nullptr,
                          config::kNetworkTaskPriority, &s_taskHandle,
                          config::kNetworkCore);
}

}  // namespace tasks::core0
