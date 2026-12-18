#include "debug/serial_monitor.h"

#include <Arduino.h>

#include "config/config.h"
#include "control/irrigation.h"
#include "control/scheduler.h"
#include "hardware/gpio.h"
#include "hardware/pump.h"
#include "hardware/rtc.h"
#include "hardware/sensors_diag.h"
#include "network/mqtt_client.h"
#include "network/wifi_manager.h"

namespace debug::serial {

namespace {

const char* describeActiveProcess() {
  const auto state = control::irrigationController.getState();
  switch (state) {
    case control::ControllerState::OPENING_LAND_VALVE:
      return "MEMBUKA VALVE LAHAN (Jeda Interlock 1s)";
    case control::ControllerState::WATERING:
      return control::irrigationController.getActiveSource() ==
                     hw::pump::WaterSource::PUPUK
                 ? "PEMUPUKAN POC BERJALAN"
                 : "PENYIRAMAN AIR BERJALAN";
    case control::ControllerState::STOPPING_SOURCE_VALVE:
      return "MENUTUP POMPA & VALVE (Jeda Interlock 1s)";
    case control::ControllerState::IDLE:
    default:
      return "STANDBY (Menunggu Perintah Web / Jadwal RTC)";
  }
}

}  // namespace

void printSystemStatus() {
  char nextSched[32] = {};
  control::localScheduler.getNextScheduleString(nextSched, sizeof(nextSched));

  const unsigned long uptimeSec = millis() / 1000UL;
  const bool wifiOk = network::wifi::isConnected();
  const bool mqttOk = network::mqtt::isConnected();
  const bool rtcOk = hw::rtc::isTimeValid();

  Serial.println();
  Serial.println(F("=================================================="));
  Serial.println(F("       BITANIC TRAINER KIT — SERIAL MONITOR       "));
  Serial.println(F("=================================================="));
  Serial.printf("Device ID  : %s (FW %s) | Uptime: %lus\n",
                config::kDeviceId, config::kFirmwareVersion, uptimeSec);
  if (wifiOk) {
    Serial.printf("WiFi       : CONNECTED (IP: %s)\n",
                  network::wifi::getLocalIp().c_str());
  } else if (network::wifi::isPortalActive()) {
    Serial.printf("WiFi       : PORTAL AP AKTIF (%s)\n", config::kWifiApName);
  } else {
    Serial.println(F("WiFi       : DISCONNECTED (Reconnecting...)"));
  }
  Serial.printf("MQTT       : %s (%s:%u %s)\n",
                mqttOk ? "CONNECTED" : "DISCONNECTED", config::kMqttBrokerHost,
                config::kMqttBrokerPort, config::kMqttUseTls ? "TLS" : "TCP");

  if (rtcOk) {
    DateTime now = hw::rtc::now();
    Serial.printf("RTC DS3231 : READY (%04u-%02u-%02u %02u:%02u:%02u WIB)\n",
                  now.year(), now.month(), now.day(), now.hour(), now.minute(),
                  now.second());
  } else {
    Serial.println(F("RTC DS3231 : INVALID / BELUM TERSINKRON"));
  }
  Serial.printf("Mode Kerja : %s\n",
                (wifiOk && mqttOk) ? "ONLINE (Web + RTC)" : "OFFLINE-FIRST (RTC)");

  Serial.println();
  Serial.println(F("[PROSES & AKSI AKTIF]"));
  Serial.printf("Proses     : %s\n", describeActiveProcess());
  Serial.printf("State Mesin: %s\n",
                control::irrigationController.getStateString());
  if (!control::irrigationController.isIdle()) {
    const uint16_t schedId = control::irrigationController.getActiveScheduleId();
    Serial.printf("Detail     : Sumber=%s | Aktif=%u laci | Pemicu=%s\n",
                  hw::pump::sourceToString(
                      control::irrigationController.getActiveSource()),
                  control::irrigationController.getActiveLandCount(),
                  schedId > 0 ? "JADWAL" : "MANUAL/WEB");
    for (uint8_t s = 1; s <= kLandValveCount; ++s) {
      if (control::irrigationController.isLandActive(s)) {
        Serial.printf("             - Lahan %u: sisa %lu s\n", s,
                      static_cast<unsigned long>(
                          control::irrigationController.getLandRemainingSeconds(s)));
      }
    }
  }
  Serial.printf("Saklar Lahan 1-3 : %s / %s / %s\n",
                hw::gpio::isLandAutoMode(1) ? "AUTO" : "MANUAL",
                hw::gpio::isLandAutoMode(2) ? "AUTO" : "MANUAL",
                hw::gpio::isLandAutoMode(3) ? "AUTO" : "MANUAL");
  Serial.printf("Relay Valve 1-3  : %s / %s / %s\n",
                hw::gpio::getRelayState(0) ? "ON" : "OFF",
                hw::gpio::getRelayState(1) ? "ON" : "OFF",
                hw::gpio::getRelayState(2) ? "ON" : "OFF");
  Serial.printf("Relay 4 (Idle)   : %s\n",
                hw::gpio::getRelayState(3) ? "ON" : "OFF");
  Serial.printf("Relay 5 (Air)    : %s | Relay 6 (Pupuk POC): %s\n",
                hw::gpio::getRelayState(4) ? "ON" : "OFF",
                hw::gpio::getRelayState(5) ? "ON" : "OFF");

  Serial.println();
  Serial.println(F("[PEMBACAAN SENSOR LIVE]"));
  hw::diag::NpkReading npk{};
  if (hw::diag::readNpk(npk)) {
    Serial.printf("Tanah 7in1 : pH=%.2f | EC=%u uS/cm | Moist=%.1f%% | Temp=%.1f C\n",
                  npk.ph, npk.ecMicroSiemensCm, npk.moisturePercent,
                  npk.temperatureC);
    Serial.printf("Hara NPK   : N=%u | P=%u | K=%u mg/kg\n", npk.nitrogenMgKg,
                  npk.phosphorusMgKg, npk.potassiumMgKg);
  } else {
    Serial.println(F("Tanah 7in1 : Tidak terbaca / timeout RS485"));
  }

  hw::diag::DhtReading dht{};
  if (hw::diag::readDht22(dht)) {
    Serial.printf("Udara DHT22: Suhu=%.1f C | Kelembapan=%.1f%%\n",
                  dht.airTemperatureC, dht.airHumidityPercent);
  } else {
    Serial.println(F("Udara DHT22: Tidak terbaca"));
  }

  hw::diag::UltrasonicReading us{};
  hw::diag::readUltrasonicsData(us);
  Serial.printf("Ultrasonic : Air=%s | Pupuk POC=%s\n",
                us.waterValid ? (String(us.waterDistanceCm, 1) + " cm").c_str()
                              : "N/A",
                us.fertilizerValid
                    ? (String(us.fertilizerDistanceCm, 1) + " cm").c_str()
                    : "N/A");

  Serial.println();
  Serial.println(F("[JADWAL OTOMATIS]"));
  Serial.printf("Tersimpan  : %u jadwal (rev %lu)%s\n",
                control::localScheduler.getActiveScheduleSet().count,
                static_cast<unsigned long>(
                    control::localScheduler.getActiveScheduleSet().revision),
                control::localScheduler.hasPendingUpdate()
                    ? " [PENDING APPLY]"
                    : "");
  Serial.printf("Berikutnya : %s\n", nextSched);
  Serial.println(F("=================================================="));
}

}  // namespace debug::serial
