#include "hardware/gpio.h"

#include "config/config.h"
#include "config/pins.h"

namespace hw::gpio {

static portMUX_TYPE s_gpioMux = portMUX_INITIALIZER_UNLOCKED;
static bool s_relayStates[kRelayCount] = {false, false, false, false, false, false};
static bool s_rawAutoStates[kLandValveCount] = {false, false, false};
static bool s_debouncedAutoStates[kLandValveCount] = {false, false, false};
static uint32_t s_lastSwitchSampleMs[kLandValveCount] = {0, 0, 0};
static bool s_landModeChanged = false;

enum class BuzzerState : uint8_t { IDLE = 0, PENDING, ON, OFF };

static portMUX_TYPE s_buzzerMux = portMUX_INITIALIZER_UNLOCKED;
static BuzzerState s_buzzerState = BuzzerState::IDLE;
static uint8_t s_buzzerRemaining = 0;
static uint16_t s_buzzerOnMs = 0;
static uint16_t s_buzzerOffMs = 0;
static uint16_t s_buzzerFreqHz = 2000;
static uint32_t s_buzzerPhaseStartMs = 0;

void initAllSafe() {
  for (uint8_t i = 0; i < kRelayCount; ++i) {
    pinMode(relayPins[i], OUTPUT);
    const uint8_t inactiveLevel = config::kRelayActiveHigh[i] ? LOW : HIGH;
    digitalWrite(relayPins[i], inactiveLevel);
    s_relayStates[i] = false;
  }

  // Initialize LED 1-3 pins as INPUT_PULLUP for Lahan 1-3 Auto/Non-Auto mode
  // LOW = AUTO (Web & schedule allowed); HIGH = MANUAL or OFF (blocked)
  const uint32_t nowMs = millis();
  for (uint8_t i = 0; i < kLandValveCount; ++i) {
    pinMode(landModePins[i], INPUT_PULLUP);
    const bool isAuto = (digitalRead(landModePins[i]) == LOW);
    s_rawAutoStates[i] = isAuto;
    s_debouncedAutoStates[i] = isAuto;
    s_lastSwitchSampleMs[i] = nowMs;
  }
  s_landModeChanged = false;
  // Note: LED 4 (GPIO 45) is unused in this firmware.

  pinMode(pins::buzzer, OUTPUT);
  digitalWrite(pins::buzzer, LOW);

  pinMode(pins::ultrasonic1Trigger, OUTPUT);
  pinMode(pins::ultrasonic1Echo, INPUT);
  pinMode(pins::ultrasonic2Trigger, OUTPUT);
  pinMode(pins::ultrasonic2Echo, INPUT);
  digitalWrite(pins::ultrasonic1Trigger, LOW);
  digitalWrite(pins::ultrasonic2Trigger, LOW);
}

void setRelay(uint8_t relayIndex, bool enabled) {
  if (relayIndex >= kRelayCount) {
    return;
  }
  portENTER_CRITICAL(&s_gpioMux);
  s_relayStates[relayIndex] = enabled;
  portEXIT_CRITICAL(&s_gpioMux);
  const uint8_t level =
      (enabled == config::kRelayActiveHigh[relayIndex]) ? HIGH : LOW;
  digitalWrite(relayPins[relayIndex], level);
}

bool getRelayState(uint8_t relayIndex) {
  if (relayIndex >= kRelayCount) {
    return false;
  }
  portENTER_CRITICAL(&s_gpioMux);
  const bool state = s_relayStates[relayIndex];
  portEXIT_CRITICAL(&s_gpioMux);
  return state;
}

void allRelaysOff() {
  // Safety-first: turn off source/pump relays (5 & 6) before land valves (1..3) and idle relay (4)
  setRelay(4, false);
  setRelay(5, false);
  setRelay(0, false);
  setRelay(1, false);
  setRelay(2, false);
  setRelay(3, false);
}

void updateLandModeInputs() {
  const uint32_t nowMs = millis();
  for (uint8_t i = 0; i < kLandValveCount; ++i) {
    const bool readingAuto = (digitalRead(landModePins[i]) == LOW);
    if (readingAuto != s_rawAutoStates[i]) {
      s_rawAutoStates[i] = readingAuto;
      s_lastSwitchSampleMs[i] = nowMs;
      continue;
    }

    if (readingAuto != s_debouncedAutoStates[i] &&
        static_cast<uint32_t>(nowMs - s_lastSwitchSampleMs[i]) >=
            config::kSwitchDebounceMs) {
      portENTER_CRITICAL(&s_gpioMux);
      s_debouncedAutoStates[i] = readingAuto;
      s_landModeChanged = true;
      portEXIT_CRITICAL(&s_gpioMux);

      Serial.printf("[GPIO] Saklar Lahan %u berubah -> %s\n", i + 1,
                    readingAuto ? "AUTO" : "NON-AUTO (MANUAL/OFF)");
    }
  }
}

bool consumeLandModeChanged() {
  portENTER_CRITICAL(&s_gpioMux);
  const bool changed = s_landModeChanged;
  s_landModeChanged = false;
  portEXIT_CRITICAL(&s_gpioMux);
  return changed;
}

bool isLandAutoMode(uint8_t landId) {
  if (landId < 1 || landId > kLandValveCount) {
    return false;
  }
  portENTER_CRITICAL(&s_gpioMux);
  const bool isAuto = s_debouncedAutoStates[landId - 1];
  portEXIT_CRITICAL(&s_gpioMux);
  return isAuto;
}

void triggerBuzzer(uint8_t count, uint16_t onMs, uint16_t offMs,
                   uint16_t freqHz) {
  if (count == 0 || onMs == 0) {
    return;
  }
  portENTER_CRITICAL(&s_buzzerMux);
  s_buzzerRemaining = count;
  s_buzzerOnMs = onMs;
  s_buzzerOffMs = offMs;
  s_buzzerFreqHz = freqHz;
  s_buzzerState = BuzzerState::PENDING;
  portEXIT_CRITICAL(&s_buzzerMux);
}

void updateBuzzer() {
  BuzzerState state;
  uint8_t remaining;
  uint16_t onMs;
  uint16_t offMs;
  uint16_t freqHz;
  uint32_t phaseStartMs;

  portENTER_CRITICAL(&s_buzzerMux);
  state = s_buzzerState;
  remaining = s_buzzerRemaining;
  onMs = s_buzzerOnMs;
  offMs = s_buzzerOffMs;
  freqHz = s_buzzerFreqHz;
  phaseStartMs = s_buzzerPhaseStartMs;
  portEXIT_CRITICAL(&s_buzzerMux);

  const uint32_t nowMs = millis();

  if (state == BuzzerState::PENDING) {
    tone(pins::buzzer, freqHz);
    portENTER_CRITICAL(&s_buzzerMux);
    s_buzzerState = BuzzerState::ON;
    s_buzzerPhaseStartMs = nowMs;
    portEXIT_CRITICAL(&s_buzzerMux);
  } else if (state == BuzzerState::ON) {
    if (static_cast<uint32_t>(nowMs - phaseStartMs) >= onMs) {
      noTone(pins::buzzer);
      digitalWrite(pins::buzzer, LOW);
      remaining = (remaining > 0) ? (remaining - 1) : 0;

      portENTER_CRITICAL(&s_buzzerMux);
      s_buzzerRemaining = remaining;
      if (remaining == 0) {
        s_buzzerState = BuzzerState::IDLE;
      } else {
        s_buzzerState = BuzzerState::OFF;
        s_buzzerPhaseStartMs = nowMs;
      }
      portEXIT_CRITICAL(&s_buzzerMux);
    }
  } else if (state == BuzzerState::OFF) {
    if (static_cast<uint32_t>(nowMs - phaseStartMs) >= offMs) {
      tone(pins::buzzer, freqHz);
      portENTER_CRITICAL(&s_buzzerMux);
      s_buzzerState = BuzzerState::ON;
      s_buzzerPhaseStartMs = nowMs;
      portEXIT_CRITICAL(&s_buzzerMux);
    }
  }
}

bool isBuzzerIdle() {
  portENTER_CRITICAL(&s_buzzerMux);
  const bool idle = (s_buzzerState == BuzzerState::IDLE);
  portEXIT_CRITICAL(&s_buzzerMux);
  return idle;
}

}  // namespace hw::gpio
