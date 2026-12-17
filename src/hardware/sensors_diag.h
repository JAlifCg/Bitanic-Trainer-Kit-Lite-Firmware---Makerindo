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

void initUarts();
void readUltrasonics();
void listenGpsUart(uint32_t durationMs = 3000);
void listenRs485Uart(uint32_t durationMs = 3000);
bool readNpk(NpkReading& reading);
void readAndPrintNpk();

}  // namespace hw::diag
