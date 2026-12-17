#include "hardware/rtc.h"

#include <WiFi.h>
#include <Wire.h>
#include <time.h>

#include "config/config.h"
#include "config/pins.h"

namespace hw::rtc {

static RTC_DS3231 s_rtc;
static bool s_rtcReady = false;
static SemaphoreHandle_t s_i2cMutex = nullptr;

static void ensureMutex() {
  if (s_i2cMutex == nullptr) {
    s_i2cMutex = xSemaphoreCreateMutex();
  }
}

bool init() {
  ensureMutex();
  Wire.begin(pins::i2cSda, pins::i2cScl);
  s_rtcReady = s_rtc.begin();
  if (!s_rtcReady) {
    Serial.println(F("[RTC] DS3231 tidak terdeteksi. Periksa kabel SDA/SCL."));
  } else if (s_rtc.lostPower()) {
    Serial.println(F("[RTC] DS3231 kehilangan daya; waktu perlu disetel."));
  }
  return s_rtcReady;
}

bool isReady() {
  return s_rtcReady;
}

bool isTimeValid() {
  if (!s_rtcReady) {
    return false;
  }
  if (xSemaphoreTake(s_i2cMutex, pdMS_TO_TICKS(100)) != pdTRUE) {
    return false;
  }
  const bool lost = s_rtc.lostPower();
  const DateTime dt = s_rtc.now();
  xSemaphoreGive(s_i2cMutex);

  if (lost) {
    return false;
  }
  return dt.year() >= 2024 && dt.year() <= 2099;
}

DateTime now() {
  if (!s_rtcReady || xSemaphoreTake(s_i2cMutex, pdMS_TO_TICKS(100)) != pdTRUE) {
    return DateTime(2000, 1, 1, 0, 0, 0);
  }
  const DateTime dt = s_rtc.now();
  xSemaphoreGive(s_i2cMutex);
  return dt;
}

void printStatus() {
  if (!s_rtcReady) {
    Serial.println(F("RTC DS3231: tidak terdeteksi."));
    return;
  }
  const DateTime dt = now();
  const bool valid = isTimeValid();
  Serial.printf("RTC DS3231: %04u-%02u-%02u %02u:%02u:%02u (%s)\n",
                dt.year(), dt.month(), dt.day(), dt.hour(), dt.minute(),
                dt.second(), valid ? "VALID" : "INVALID/LOST_POWER");
}

bool syncFromNtp() {
  if (!s_rtcReady) {
    Serial.println(F("[RTC] Perangkat tidak tersedia."));
    return false;
  }
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println(F("[RTC] WiFi belum terhubung."));
    return false;
  }

  Serial.println(F("[RTC] Sinkronisasi waktu dari NTP..."));
  configTime(config::kUtcOffsetSeconds, 0, "pool.ntp.org", "time.nist.gov");

  struct tm timeInfo {};
  if (!getLocalTime(&timeInfo, 15000)) {
    Serial.println(F("[RTC] Gagal mengambil waktu NTP."));
    return false;
  }

  if (xSemaphoreTake(s_i2cMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
    s_rtc.adjust(DateTime(timeInfo.tm_year + 1900, timeInfo.tm_mon + 1,
                          timeInfo.tm_mday, timeInfo.tm_hour, timeInfo.tm_min,
                          timeInfo.tm_sec));
    xSemaphoreGive(s_i2cMutex);
  }
  Serial.println(F("[RTC] Waktu berhasil disinkronkan dari NTP."));
  printStatus();
  return true;
}

bool setDateTime(int year, int month, int day, int hour, int minute, int second) {
  if (!s_rtcReady) {
    return false;
  }
  if (year < 2000 || year > 2099 || month < 1 || month > 12 || day < 1 ||
      day > 31 || hour < 0 || hour > 23 || minute < 0 || minute > 59 ||
      second < 0 || second > 59) {
    return false;
  }

  if (xSemaphoreTake(s_i2cMutex, pdMS_TO_TICKS(200)) != pdTRUE) {
    return false;
  }
  s_rtc.adjust(DateTime(year, month, day, hour, minute, second));
  xSemaphoreGive(s_i2cMutex);
  return true;
}

void scanI2cBus() {
  ensureMutex();
  if (xSemaphoreTake(s_i2cMutex, pdMS_TO_TICKS(500)) != pdTRUE) {
    Serial.println(F("[I2C] Bus sibuk."));
    return;
  }
  Serial.printf("Scan I2C (SDA GPIO%u, SCL GPIO%u):\n", pins::i2cSda,
                pins::i2cScl);
  uint8_t found = 0;
  for (uint8_t address = 1; address < 127; ++address) {
    Wire.beginTransmission(address);
    if (Wire.endTransmission() == 0) {
      Serial.printf("  ditemukan di 0x%02X\n", address);
      ++found;
    }
  }
  xSemaphoreGive(s_i2cMutex);

  if (found == 0) {
    Serial.println(F("  tidak ada perangkat terdeteksi."));
  }
}

}  // namespace hw::rtc
