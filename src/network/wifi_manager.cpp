#include "network/wifi_manager.h"

#include <WiFi.h>
#include <WiFiManager.h>

#include "config/config.h"
#include "hardware/gpio.h"
#include "hardware/rtc.h"

namespace network::wifi {

static WiFiManager s_wifiManager;
static uint32_t s_lastReconnectAttemptMs = 0;
static bool s_portalRequested = false;
static bool s_wasConnected = false;

static void onApBroadcasting(WiFiManager* mgr) {
  Serial.printf("[WiFi] WiFiManager broadcasting AP: %s (IP %s)\n",
                mgr->getConfigPortalSSID().c_str(),
                WiFi.softAPIP().toString().c_str());
  // Buzzer beep 2 kali saat WiFiManager mulai broadcast
  hw::gpio::triggerBuzzer(2, 150, 150);
}

static void handleConnectedTransition() {
  Serial.printf("[WiFi] Terhubung ke %s, IP %s\n", WiFi.SSID().c_str(),
                WiFi.localIP().toString().c_str());
  // Buzzer bunyi 2 detik saat WiFi berhasil konek
  hw::gpio::triggerBuzzer(1, 2000, 0);
  // Sinkronkan RTC dari NTP setiap kali WiFi baru terhubung
  hw::rtc::syncFromNtp();
}

void init() {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  s_wifiManager.setConnectTimeout(config::kWifiConnectTimeoutSec);
  s_wifiManager.setConfigPortalTimeout(config::kWifiPortalTimeoutSec);
  s_wifiManager.setAPCallback(onApBroadcasting);
}

bool connectSaved() {
  Serial.println(F("[WiFi] Mencoba koneksi ke SSID tersimpan..."));
  if (s_wifiManager.autoConnect(config::kWifiApName)) {
    s_wasConnected = true;
    handleConnectedTransition();
    return true;
  }

  s_wasConnected = false;
  Serial.println(F("[WiFi] Koneksi/portal timeout; berjalan dalam mode offline-first."));
  return false;
}

void startConfigPortal() {
  s_portalRequested = true;
}

void update() {
  if (s_portalRequested) {
    s_portalRequested = false;
    Serial.printf("[WiFi] Membuka WiFiManager Portal (%s)...\n",
                  config::kWifiApName);
    if (s_wifiManager.startConfigPortal(config::kWifiApName)) {
      s_wasConnected = true;
      handleConnectedTransition();
    } else {
      Serial.println(F("[WiFi] Portal ditutup/timeout."));
    }
    return;
  }

  const bool connectedNow = (WiFi.status() == WL_CONNECTED);
  if (connectedNow && !s_wasConnected) {
    s_wasConnected = true;
    handleConnectedTransition();
    return;
  }

  if (!connectedNow) {
    s_wasConnected = false;
    const uint32_t nowMs = millis();
    if (static_cast<uint32_t>(nowMs - s_lastReconnectAttemptMs) >= 15000UL) {
      s_lastReconnectAttemptMs = nowMs;
      WiFi.reconnect();
    }
  }
}

bool isConnected() {
  return WiFi.status() == WL_CONNECTED;
}

void printStatus() {
  if (isConnected()) {
    Serial.printf("WiFi: CONNECTED | SSID=%s | IP=%s | RSSI=%d dBm\n",
                  WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(),
                  WiFi.RSSI());
  } else {
    Serial.println(F("WiFi: DISCONNECTED (Offline mode)"));
  }
}

}  // namespace network::wifi
