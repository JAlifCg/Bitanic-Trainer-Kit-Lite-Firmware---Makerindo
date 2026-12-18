#include "hardware/sensors_diag.h"

#include <DHT.h>
#include <algorithm>
#include <cmath>

#include "config/config.h"
#include "config/pins.h"

namespace hw::diag {

static HardwareSerial s_gpsSerial(2);
static HardwareSerial s_rs485Serial(0);
static DHT s_dht(pins::dht22, DHT22);
static bool s_dhtInitialized = false;
static uint32_t s_lastDhtReadMs = 0;
static DhtReading s_lastDhtReading = {};
static bool s_hasLastDhtReading = false;

static float readDistanceCm(uint8_t triggerPin, uint8_t echoPin) {
  digitalWrite(triggerPin, LOW);
  delayMicroseconds(3);
  digitalWrite(triggerPin, HIGH);
  delayMicroseconds(10);
  digitalWrite(triggerPin, LOW);

  const unsigned long duration = pulseIn(echoPin, HIGH, 30000UL);
  if (duration == 0) {
    return -1.0F;
  }
  return duration * 0.0343F / 2.0F;
}

static void printDistance(const char* label, float distanceCm) {
  if (distanceCm < 0.0F) {
    Serial.printf("%s: tidak ada echo (timeout)\n", label);
  } else {
    Serial.printf("%s: %.1f cm\n", label, distanceCm);
  }
}

void initUarts() {
  s_gpsSerial.begin(config::kGpsUartBaud, SERIAL_8N1, pins::gpsRx, pins::gpsTx);
  s_rs485Serial.setRxBufferSize(256);
  s_rs485Serial.begin(config::kNpkUartBaud, SERIAL_8N1, pins::rs485Rx,
                      pins::rs485Tx);
}

void initDht() {
  s_dht.begin();
  s_dhtInitialized = true;
}

static float readMedianDistanceCm(uint8_t triggerPin, uint8_t echoPin) {
  float samples[3] = {-1.0F, -1.0F, -1.0F};
  uint8_t validCount = 0;

  for (uint8_t i = 0; i < 3; ++i) {
    const float d = readDistanceCm(triggerPin, echoPin);
    if (d >= 0.5F && d <= 400.0F) {
      samples[validCount++] = d;
    }
    if (i < 2) {
      vTaskDelay(pdMS_TO_TICKS(15));
    }
  }

  if (validCount == 0) {
    return -1.0F;
  }
  if (validCount == 1) {
    return samples[0];
  }
  if (validCount == 2) {
    return (samples[0] + samples[1]) * 0.5F;
  }

  // Sort 3 samples and return median
  if (samples[0] > samples[1]) std::swap(samples[0], samples[1]);
  if (samples[1] > samples[2]) std::swap(samples[1], samples[2]);
  if (samples[0] > samples[1]) std::swap(samples[0], samples[1]);
  return samples[1];
}

void readUltrasonics() {
  printDistance("Ultrasonic 1 (Air)",
                readMedianDistanceCm(pins::ultrasonic1Trigger,
                                     pins::ultrasonic1Echo));
  printDistance("Ultrasonic 2 (Pupuk)",
                readMedianDistanceCm(pins::ultrasonic2Trigger,
                                     pins::ultrasonic2Echo));
}

bool readUltrasonicsData(UltrasonicReading& reading) {
  reading.waterDistanceCm =
      readMedianDistanceCm(pins::ultrasonic1Trigger, pins::ultrasonic1Echo);
  reading.waterValid = (reading.waterDistanceCm >= 0.5F);

  vTaskDelay(pdMS_TO_TICKS(20));

  reading.fertilizerDistanceCm =
      readMedianDistanceCm(pins::ultrasonic2Trigger, pins::ultrasonic2Echo);
  reading.fertilizerValid = (reading.fertilizerDistanceCm >= 0.5F);

  return reading.waterValid || reading.fertilizerValid;
}

static void listenUart(HardwareSerial& uart, const char* label, uint32_t durationMs) {
  while (uart.available()) {
    uart.read();
  }

  Serial.printf("%s: menerima data selama %lu ms...\n", label,
                static_cast<unsigned long>(durationMs));
  const unsigned long startedAt = millis();
  bool received = false;
  while (millis() - startedAt < durationMs) {
    while (uart.available()) {
      const uint8_t value = static_cast<uint8_t>(uart.read());
      if (value >= 32 && value <= 126) {
        Serial.write(value);
      } else {
        Serial.printf("<%02X>", value);
      }
      received = true;
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
  Serial.println();
  if (!received) {
    Serial.println(F("Tidak ada data diterima."));
  }
}

void listenGpsUart(uint32_t durationMs) {
  listenUart(s_gpsSerial, "GPS UART (RX GPIO17)", durationMs);
}

void listenRs485Uart(uint32_t durationMs) {
  listenUart(s_rs485Serial, "RS485 UART (RX GPIO2, TX GPIO1)", durationMs);
}

static uint16_t modbusCrc(const uint8_t* data, size_t length) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < length; ++i) {
    crc ^= data[i];
    for (uint8_t bit = 0; bit < 8; ++bit) {
      if ((crc & 0x0001) != 0) {
        crc = static_cast<uint16_t>((crc >> 1) ^ 0xA001);
      } else {
        crc = static_cast<uint16_t>(crc >> 1);
      }
    }
  }
  return crc;
}

bool readNpk(NpkReading& reading) {
  constexpr size_t requestLength = 8;
  constexpr size_t responseLength = 5 + (config::kNpkRegisterCount * 2);
  uint8_t request[requestLength] = {
      config::kNpkSlaveAddress,
      0x03,
      static_cast<uint8_t>(config::kNpkRegisterStart >> 8),
      static_cast<uint8_t>(config::kNpkRegisterStart & 0xFF),
      static_cast<uint8_t>(config::kNpkRegisterCount >> 8),
      static_cast<uint8_t>(config::kNpkRegisterCount & 0xFF),
      0,
      0};

  const uint16_t requestCrc = modbusCrc(request, requestLength - 2);
  request[6] = static_cast<uint8_t>(requestCrc & 0xFF);
  request[7] = static_cast<uint8_t>(requestCrc >> 8);

  while (s_rs485Serial.available() > 0) {
    s_rs485Serial.read();
  }

  s_rs485Serial.write(request, sizeof(request));
  s_rs485Serial.flush();

  uint8_t response[responseLength] = {};
  size_t received = 0;
  const uint32_t startedAt = millis();
  while (received < responseLength &&
         static_cast<uint32_t>(millis() - startedAt) <
             config::kNpkResponseTimeoutMs) {
    while (s_rs485Serial.available() > 0 && received < responseLength) {
      response[received++] = static_cast<uint8_t>(s_rs485Serial.read());
    }
    vTaskDelay(pdMS_TO_TICKS(1));
  }

  if (received != responseLength || response[0] != config::kNpkSlaveAddress ||
      response[1] != 0x03 || response[2] != config::kNpkRegisterCount * 2) {
    Serial.printf("[NPK] Gagal/timeout membaca sensor (diterima %u/%u byte).\n",
                  static_cast<unsigned>(received),
                  static_cast<unsigned>(responseLength));
    return false;
  }

  const uint16_t receivedCrc =
      static_cast<uint16_t>(response[responseLength - 2]) |
      static_cast<uint16_t>(response[responseLength - 1] << 8);
  if (modbusCrc(response, responseLength - 2) != receivedCrc) {
    Serial.println(F("[NPK] CRC Modbus tidak cocok."));
    return false;
  }

  reading.moisturePercent =
      static_cast<uint16_t>((response[3] << 8) | response[4]) / 10.0F;
  reading.temperatureC =
      static_cast<int16_t>((static_cast<uint16_t>(response[5]) << 8) |
                           response[6]) /
      10.0F;
  reading.ecMicroSiemensCm =
      static_cast<uint16_t>((response[7] << 8) | response[8]);
  reading.ph = static_cast<uint16_t>((response[9] << 8) | response[10]) / 10.0F;
  reading.nitrogenMgKg =
      static_cast<uint16_t>((response[11] << 8) | response[12]);
  reading.phosphorusMgKg =
      static_cast<uint16_t>((response[13] << 8) | response[14]);
  reading.potassiumMgKg =
      static_cast<uint16_t>((response[15] << 8) | response[16]);
  return true;
}

void readAndPrintNpk() {
  NpkReading reading = {};
  if (readNpk(reading)) {
    Serial.println(F("=== Pembacaan Sensor NPK 7-in-1 ==="));
    Serial.printf("Kelembapan tanah : %.1f %%\n", reading.moisturePercent);
    Serial.printf("Suhu tanah       : %.1f C\n", reading.temperatureC);
    Serial.printf("EC               : %u uS/cm\n", reading.ecMicroSiemensCm);
    Serial.printf("pH               : %.1f\n", reading.ph);
    Serial.printf("Nitrogen (N)     : %u mg/kg\n", reading.nitrogenMgKg);
    Serial.printf("Fosfor (P)       : %u mg/kg\n", reading.phosphorusMgKg);
    Serial.printf("Kalium (K)       : %u mg/kg\n", reading.potassiumMgKg);
  }
}

bool readDht22(DhtReading& reading) {
  if (!s_dhtInitialized) {
    initDht();
  }

  const uint32_t nowMs = millis();
  if (s_hasLastDhtReading &&
      static_cast<uint32_t>(nowMs - s_lastDhtReadMs) < 2000UL) {
    reading = s_lastDhtReading;
    return true;
  }

  const float hum = s_dht.readHumidity();
  const float temp = s_dht.readTemperature();
  if (std::isnan(hum) || std::isnan(temp)) {
    Serial.println(F("[DHT22] Gagal membaca suhu/kelembapan udara (NaN)."));
    return false;
  }

  s_lastDhtReadMs = nowMs;
  s_lastDhtReading.airTemperatureC = temp;
  s_lastDhtReading.airHumidityPercent = hum;
  s_hasLastDhtReading = true;
  reading = s_lastDhtReading;
  return true;
}

void readAndPrintDht22() {
  DhtReading reading = {};
  if (readDht22(reading)) {
    Serial.println(F("=== Pembacaan Sensor Udara DHT22 ==="));
    Serial.printf("Suhu udara       : %.1f C\n", reading.airTemperatureC);
    Serial.printf("Kelembapan udara : %.1f %%\n", reading.airHumidityPercent);
  }
}

}  // namespace hw::diag
