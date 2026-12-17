#pragma once

#include <Arduino.h>

namespace network::wifi {

void init();
bool connectSaved();
void startConfigPortal();
void update();
bool isConnected();
void printStatus();

}  // namespace network::wifi
