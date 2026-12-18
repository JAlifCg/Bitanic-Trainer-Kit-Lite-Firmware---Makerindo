#include "network/wifi_manager.h"

#include <MakerindoWiFiManager.h>
#include <WiFi.h>

#include "config/config.h"
#include "hardware/gpio.h"
#include "hardware/rtc.h"

namespace network::wifi {

static MakerindoWiFiManager s_wifiManager;
static bool s_wasConnected = false;
static bool s_wasApActive = false;

static void handleApActivatedTransition() {
  Serial.printf("[WiFi] MakerindoWiFiManager AP aktif: %s (http://%s)\n",
                config::kWifiApName, s_wifiManager.accessPointIP().c_str());
  // Buzzer beep 2 kali saat AP konfigurasi mulai broadcast
  hw::gpio::triggerBuzzer(2, 150, 150);
}

static void handleConnectedTransition() {
  Serial.printf("[WiFi] Terhubung ke %s, IP %s\n", WiFi.SSID().c_str(),
                s_wifiManager.localIP().c_str());
  // Buzzer bunyi 2 detik saat WiFi berhasil konek
  hw::gpio::triggerBuzzer(1, 2000, 0);
  // Sinkronkan RTC dari NTP setiap kali WiFi baru terhubung
  hw::rtc::syncFromNtp();
}

void init() {
  s_wasConnected = false;
  s_wasApActive = false;
}

bool connectSaved() {
  Serial.println(F("[WiFi] Mencoba koneksi ke SSID tersimpan (MakerindoWiFiManager)..."));
  s_wifiManager.begin(config::kWifiApName, config::kWifiApPassword,
                      config::kWifiPrefsNamespace,
                      config::kWifiConnectTimeoutMs);

  const bool connectedNow = s_wifiManager.isConnected();
  const bool apActiveNow = ((WiFi.getMode() & WIFI_AP) != 0);

  if (connectedNow) {
    s_wasConnected = true;
    s_wasApActive = false;
    handleConnectedTransition();
    return true;
  }

  s_wasConnected = false;
  if (apActiveNow) {
    s_wasApActive = true;
    handleApActivatedTransition();
  }
  Serial.println(F("[WiFi] Belum terhubung; portal lokal aktif & scheduler tetap berjalan offline-first."));
  return false;
}

void update() {
  s_wifiManager.loop();

  const bool connectedNow = s_wifiManager.isConnected();
  const bool apActiveNow = ((WiFi.getMode() & WIFI_AP) != 0);

  if (apActiveNow && !s_wasApActive) {
    s_wasApActive = true;
    handleApActivatedTransition();
  } else if (!apActiveNow) {
    s_wasApActive = false;
  }

  if (connectedNow && !s_wasConnected) {
    s_wasConnected = true;
    handleConnectedTransition();
  } else if (!connectedNow) {
    s_wasConnected = false;
  }
}

bool isConnected() {
  return s_wifiManager.isConnected();
}

bool isPortalActive() {
  return (WiFi.getMode() & WIFI_AP) != 0;
}

String getLocalIp() {
  return s_wifiManager.localIP();
}

void printStatus() {
  if (isConnected()) {
    Serial.printf("WiFi: CONNECTED | SSID=%s | IP=%s | RSSI=%d dBm\n",
                  WiFi.SSID().c_str(), s_wifiManager.localIP().c_str(),
                  WiFi.RSSI());
  } else if ((WiFi.getMode() & WIFI_AP) != 0) {
    Serial.printf("WiFi: AP PORTAL (%s @ %s) - Offline mode\n",
                  config::kWifiApName, s_wifiManager.accessPointIP().c_str());
  } else {
    Serial.println(F("WiFi: DISCONNECTED (Offline mode)"));
  }
}

}  // namespace network::wifi
