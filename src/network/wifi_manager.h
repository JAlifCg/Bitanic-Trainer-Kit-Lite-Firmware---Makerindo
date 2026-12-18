#pragma once

#include <Arduino.h>

namespace network::wifi {

void init();
bool connectSaved();
void update();
bool isConnected();
bool isPortalActive();
String getLocalIp();
void printStatus();

}  // namespace network::wifi
