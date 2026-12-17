#pragma once

#include <Arduino.h>

/**
 * @brief Locked GPIO pin mapping for Bitanic Lite Plus (ESP32-S3).
 *
 * Original pins from reference main.cpp are preserved.
 * Hardware layout update:
 * - relay1 (GPIO 13): Valve Lahan 1
 * - relay2 (GPIO 12): Valve Lahan 2
 * - relay3 (GPIO 11): Valve Lahan 3
 * - relay4 (GPIO 10): Valve Air + Pompa (hardware-coupled)
 * - relay5 (GPIO 3) : Valve Pupuk + Pompa (hardware-coupled, replaces PIR on GPIO 3)
 *
 * Unused sensors (kept for audit traceability, not initialized):
 * - soil1 (GPIO 4), soil2 (GPIO 5), dht22 (GPIO 35)
 */
namespace pins {
// Unused in Smart Irrigation v1 (preserved from original source)
constexpr uint8_t soil1 = 4;
constexpr uint8_t soil2 = 5;
constexpr uint8_t dht22 = 35;

// Actuators: 5 Relay channels (Active-HIGH)
constexpr uint8_t relay1 = 13;  // Valve Lahan 1
constexpr uint8_t relay2 = 12;  // Valve Lahan 2
constexpr uint8_t relay3 = 11;  // Valve Lahan 3
constexpr uint8_t relay4 = 10;  // Valve Air + Pompa
constexpr uint8_t relay5 = 3;   // Valve Pupuk + Pompa (new relay module on GPIO 3)

// Indicators & Buzzer
// Note: led1..led3 are repurposed as INPUT_PULLUP land Auto/Manual mode inputs:
//   led1 (GPIO 21) -> Lahan 1 mode (LOW = AUTO/allowed, HIGH = MANUAL/blocked)
//   led2 (GPIO 47) -> Lahan 2 mode (LOW = AUTO/allowed, HIGH = MANUAL/blocked)
//   led3 (GPIO 48) -> Lahan 3 mode (LOW = AUTO/allowed, HIGH = MANUAL/blocked)
//   led4 (GPIO 45) -> Unused
constexpr uint8_t led1 = 21;
constexpr uint8_t led2 = 47;
constexpr uint8_t led3 = 48;
constexpr uint8_t led4 = 45;
constexpr uint8_t buzzer = 38;

// I2C (RTC DS3231)
constexpr uint8_t i2cSda = 8;
constexpr uint8_t i2cScl = 9;

// UARTs (GPS & RS485 NPK - optional diagnostics)
constexpr uint8_t gpsRx = 17;
constexpr uint8_t gpsTx = 18;
constexpr uint8_t rs485Rx = 2;
constexpr uint8_t rs485Tx = 1;

// Ultrasonic (optional diagnostics)
constexpr uint8_t ultrasonic1Trigger = 36;
constexpr uint8_t ultrasonic1Echo = 37;
constexpr uint8_t ultrasonic2Trigger = 16;
constexpr uint8_t ultrasonic2Echo = 15;
}  // namespace pins

constexpr uint8_t kRelayCount = 5;
constexpr uint8_t kLandValveCount = 3;
constexpr uint8_t kLedCount = 4;

constexpr uint8_t relayPins[kRelayCount] = {
    pins::relay1, pins::relay2, pins::relay3, pins::relay4, pins::relay5};

constexpr uint8_t ledPins[kLedCount] = {
    pins::led1, pins::led2, pins::led3, pins::led4};

constexpr uint8_t landModePins[kLandValveCount] = {
    pins::led1, pins::led2, pins::led3};
