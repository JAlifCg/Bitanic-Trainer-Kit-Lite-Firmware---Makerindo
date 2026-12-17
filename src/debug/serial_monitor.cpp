#include "debug/serial_monitor.h"

#include <Arduino.h>

#include "config/config.h"
#include "control/irrigation.h"
#include "control/scheduler.h"
#include "hardware/gpio.h"
#include "hardware/pump.h"
#include "hardware/rtc.h"
#include "network/mqtt_client.h"
#include "network/wifi_manager.h"

namespace debug::serial {

void printSystemStatus() {
  char nextSched[32] = {};
  control::localScheduler.getNextScheduleString(nextSched, sizeof(nextSched));

  Serial.println();
  Serial.println(F("================================"));
  Serial.println(F("     SMART IRRIGATION STATUS    "));
  Serial.println(F("================================"));
  Serial.printf("Device ID  : %s (FW %s)\n", config::kDeviceId,
                config::kFirmwareVersion);
  Serial.printf("WiFi       : %s\n",
                network::wifi::isConnected() ? "CONNECTED" : "DISCONNECTED");
  Serial.printf("MQTT       : %s\n",
                network::mqtt::isConnected() ? "CONNECTED" : "DISCONNECTED");
  Serial.printf("RTC        : %s\n",
                hw::rtc::isTimeValid() ? "READY" : "INVALID/NOT_SET");
  Serial.printf("Mode       : %s\n",
                (network::wifi::isConnected() && network::mqtt::isConnected())
                    ? "ONLINE"
                    : "OFFLINE-FIRST");
  Serial.println();
  Serial.println(F("WATERING STATUS"));
  Serial.printf("State      : %s\n",
                control::irrigationController.getStateString());
  Serial.printf("Active Land: %u | Source: %s | Rem: %lu s\n",
                control::irrigationController.getActiveLand(),
                hw::pump::sourceToString(
                    control::irrigationController.getActiveSource()),
                static_cast<unsigned long>(
                    control::irrigationController.getRemainingSeconds()));
  Serial.printf("Relay 1-3 (Valve Lahan): %s / %s / %s\n",
                hw::gpio::getRelayState(0) ? "ON" : "OFF",
                hw::gpio::getRelayState(1) ? "ON" : "OFF",
                hw::gpio::getRelayState(2) ? "ON" : "OFF");
  Serial.printf("Panel Mode Lahan 1-3   : %s / %s / %s\n",
                hw::gpio::isLandAutoMode(1) ? "AUTO" : "MANUAL",
                hw::gpio::isLandAutoMode(2) ? "AUTO" : "MANUAL",
                hw::gpio::isLandAutoMode(3) ? "AUTO" : "MANUAL");
  Serial.printf("Relay 4 (Air+Pompa)    : %s\n",
                hw::gpio::getRelayState(3) ? "ON" : "OFF");
  Serial.printf("Relay 5 (Pupuk+Pompa)  : %s\n",
                hw::gpio::getRelayState(4) ? "ON" : "OFF");
  Serial.println();
  Serial.println(F("SCHEDULE"));
  Serial.printf("Active     : %u (rev %lu)\n",
                control::localScheduler.getActiveScheduleSet().count,
                static_cast<unsigned long>(
                    control::localScheduler.getActiveScheduleSet().revision));
  Serial.printf("Next       : %s\n", nextSched);
  Serial.println(F("================================"));
}

}  // namespace debug::serial
