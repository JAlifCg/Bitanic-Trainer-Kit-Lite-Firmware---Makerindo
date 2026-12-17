#pragma once

#include <Arduino.h>
#include <RTClib.h>

namespace hw::rtc {

bool init();
bool isReady();
bool isTimeValid();
DateTime now();
void printStatus();
bool syncFromNtp();
bool setDateTime(int year, int month, int day, int hour, int minute, int second);
void scanI2cBus();

}  // namespace hw::rtc
