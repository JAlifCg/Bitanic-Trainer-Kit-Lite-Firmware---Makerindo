#include <Arduino.h>

#include "config/config.h"
#include "control/irrigation.h"
#include "control/scheduler.h"
#include "debug/serial_monitor.h"
#include "hardware/gpio.h"
#include "hardware/rtc.h"
#include "hardware/sensors_diag.h"
#include "network/mqtt_client.h"
#include "network/wifi_manager.h"
#include "tasks/core0_network.h"
#include "tasks/core1_control.h"

void setup() {
  // 1. Start Serial Monitor (output-only diagnostics at 115200 baud)
  Serial.begin(115200);
  delay(100);
  Serial.printf("\n[BOOT] Smart Irrigation ESP32-S3 (FW %s)\n",
                config::kFirmwareVersion);

  // 2. Safe initialization: all 5 relays OFF (LOW), buzzer safe
  hw::gpio::initAllSafe();

  // 3. Initialize UARTs (GPS & RS485 NPK) and DHT22 ambient air sensor
  // Note: Analog Soil Moisture (GPIO 4/5) and LED 4 (GPIO 45) remain unused.
  hw::diag::initUarts();
  hw::diag::initDht();

  // 4. Initialize I2C & RTC DS3231
  hw::rtc::init();

  // 5-6. Initialize Irrigation Controller & load NVS schedules
  control::irrigationController.init();
  control::localScheduler.init();

  // 7. Initialize network modules (non-blocking)
  network::wifi::init();
  network::mqtt::init();

  // 8. Start Core 1 Control Task (runs offline scheduler immediately)
  tasks::core1::startTask();

  // 9. Start Core 0 Network Task (WiFi + MQTT without blocking Core 1)
  tasks::core0::startTask();

  Serial.println(F("[BOOT] Mode integrasi penuh siap. Semua relay OFF."));
  debug::serial::printSystemStatus();
}

void loop() {
  // Update non-blocking buzzer pattern
  hw::gpio::updateBuzzer();

  // Check RTC 10 seconds after boot: if still not detected, flip-flop buzzer 3x
  static bool rtcBootAlertHandled = false;
  if (!rtcBootAlertHandled && millis() >= 10000UL &&
      hw::gpio::isBuzzerIdle()) {
    rtcBootAlertHandled = true;
    if (!hw::rtc::isReady()) {
      hw::rtc::init();
    }
    if (!hw::rtc::isReady()) {
      Serial.println(
          F("[RTC] PERINGATAN: DS3231 tidak terbaca setelah 10 detik!"));
      hw::gpio::triggerBuzzer(3, 250, 250);
    }
  }

  const uint32_t nowMs = millis();

  // Check MQTT connection: if WiFi is up but MQTT stays disconnected for 10s, flip-flop buzzer 5x (once per incident)
  static bool mqttDisconnectedTracked = false;
  static uint32_t mqttDisconnectedSinceMs = 0;
  static bool mqttDisconnectAlertPlayed = false;
  if (network::mqtt::isConnected() || !network::wifi::isConnected()) {
    mqttDisconnectedTracked = false;
    mqttDisconnectAlertPlayed = false;
  } else {
    if (!mqttDisconnectedTracked) {
      mqttDisconnectedTracked = true;
      mqttDisconnectedSinceMs = nowMs;
    } else if (!mqttDisconnectAlertPlayed &&
               static_cast<uint32_t>(nowMs - mqttDisconnectedSinceMs) >= 10000UL &&
               hw::gpio::isBuzzerIdle()) {
      mqttDisconnectAlertPlayed = true;
      Serial.println(
          F("[MQTT] PERINGATAN: Broker MQTT tidak terhubung selama 10 detik!"));
      hw::gpio::triggerBuzzer(5, 250, 250);
    }
  }

  // Periodic output-only status log every 30 seconds
  static uint32_t lastStatusPrintMs = 0;
  if (static_cast<uint32_t>(nowMs - lastStatusPrintMs) >= 30000UL) {
    lastStatusPrintMs = nowMs;
    debug::serial::printSystemStatus();
  }

  vTaskDelay(pdMS_TO_TICKS(20));
}
