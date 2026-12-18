#pragma once

#include <Arduino.h>

namespace hw::diag {

struct NpkReading {
  float moisturePercent;
  float temperatureC;
  uint16_t ecMicroSiemensCm;
  float ph;
  uint16_t nitrogenMgKg;
  uint16_t phosphorusMgKg;
  uint16_t potassiumMgKg;
};

struct DhtReading {
  float airTemperatureC;
  float airHumidityPercent;
};

struct UltrasonicReading {
  float waterDistanceCm;
  bool waterValid;
  float fertilizerDistanceCm;
  bool fertilizerValid;
};

void initUarts();
void initDht();
void readUltrasonics();
bool readUltrasonicsData(UltrasonicReading& reading);
void listenGpsUart(uint32_t durationMs = 3000);
void listenRs485Uart(uint32_t durationMs = 3000);
bool readNpk(NpkReading& reading);
void readAndPrintNpk();
bool readDht22(DhtReading& reading);
void readAndPrintDht22();

}  // namespace hw::diag
