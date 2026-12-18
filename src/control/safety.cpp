#include "control/safety.h"

#include "config/config.h"
#include "config/pins.h"
#include "hardware/gpio.h"

namespace control::safety {

static bool s_faulted = false;

bool validateWateringRequest(uint8_t landId, uint32_t durationSeconds,
                             hw::pump::WaterSource source,
                             hw::pump::WaterSource activeSource,
                             bool landAlreadyActive, bool isStopping,
                             const char*& rejectReason) {
  if (s_faulted) {
    rejectReason = "Sistem dalam kondisi FAULT, reset fault terlebih dahulu";
    return false;
  }
  if (isStopping) {
    rejectReason = "Sistem sedang menutup valve pompa, coba beberapa saat lagi";
    return false;
  }
  if (landId < 1 || landId > kLandValveCount) {
    rejectReason = "ID lahan harus bernilai 1, 2, atau 3";
    return false;
  }
  if (landAlreadyActive) {
    rejectReason = "Lahan tersebut sudah sedang menyiram";
    return false;
  }
  if (source != hw::pump::WaterSource::AIR &&
      source != hw::pump::WaterSource::PUPUK) {
    rejectReason = "Sumber air/pupuk tidak valid";
    return false;
  }
  if (activeSource != hw::pump::WaterSource::NONE && activeSource != source) {
    rejectReason = "Sumber pompa berbeda (Air dan Pupuk POC tidak bisa bersamaan)";
    return false;
  }
  if (!hw::gpio::isLandAutoMode(landId)) {
    rejectReason =
        "Panel lahan dalam mode MANUAL (pin selector belum ter-trigger LOW)";
    return false;
  }
  if (durationSeconds < config::kMinWateringDurationSec ||
      durationSeconds > config::kMaxWateringDurationSec) {
    rejectReason = "Durasi di luar batas keselamatan (1 - 1800 detik)";
    return false;
  }
  rejectReason = nullptr;
  return true;
}

void emergencyStop(const char* reason) {
  hw::gpio::allRelaysOff();
  s_faulted = false;
  Serial.printf("[SAFETY] EMERGENCY STOP: %s\n",
                reason ? reason : "manual");
}

bool isFaulted() {
  return s_faulted;
}

void clearFault() {
  s_faulted = false;
}

}  // namespace control::safety
