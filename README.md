# Smart Irrigation System — Bitanic Trainer Kit Lite (ESP32-S3)

Firmware **Smart Irrigation** berbasis **ESP32-S3 (PlatformIO / Arduino Framework)** dengan arsitektur **dual-core FreeRTOS** dan prinsip **offline-first**. Sistem tetap menjalankan jadwal penyiraman lokal menggunakan **RTC DS3231** dan **NVS (`Preferences`)** meskipun koneksi WiFi atau broker MQTT terputus.

---

## 1. Fitur Utama

- **Dual-Core FreeRTOS:**
  - **Core 0 (`Core0Network`):** Menangani WiFiManager, auto-reconnect WiFi, koneksi MQTT private broker, publish status, dan validasi pesan masuk. Task jaringan tidak pernah mengendalikan GPIO aktuator secara langsung.
  - **Core 1 (`Core1Control`):** Menjalankan `IrrigationController`, `LocalScheduler`, `SafetyManager`, dan penyimpanan NVS secara independen (offline-first). Komunikasi dari Core 0 ke Core 1 menggunakan FreeRTOS Queue (`s_cmdQueue`).
- **Interlock Penyiraman 1 Detik:**
  1. Buka **Valve Lahan** (`Relay 1–3`) terlebih dahulu (maksimal 1 valve lahan aktif dalam satu waktu).
  2. Tunggu **1000 ms** (`kInterlockDelayMs`).
  3. Aktifkan **Valve Air + Pompa** (`Relay 4`) atau **Valve Pupuk + Pompa** (`Relay 5`).
  4. Setelah durasi selesai (atau dihentikan), matikan `Relay 4/5` terlebih dahulu, tunggu **1000 ms**, lalu tutup `Relay 1–3`.
- **Interlock Selektor Panel Auto / Manual (`INPUT_PULLUP`):**
  - Pin `LED 1–3` difungsikan sebagai input selector mode panel masing-masing lahan (`LOW` = mode **AUTO** / boleh disiram, `HIGH` = mode **MANUAL** / ditolak).
  - Jika selektor dipindahkan ke mode MANUAL saat penyiraman sedang berlangsung, sistem otomatis menghentikan penyiraman dengan aman.
- **Penyimpanan Jadwal NVS Atomik & Handshake MQTT:**
  - Dual-slot NVS dengan CRC32 dan *readback verification* sebelum commit.
  - Mendukung handshake aplikasi (`RECEIVED` → `COMMITTED` / `STORED_PENDING_APPLY` / `REJECTED` / `FAILED`) serta idempotency berbasis `message_id`.
- **Sinkronisasi RTC DS3231 Otomatis:**
  - RTC disinkronkan dari NTP (UTC+7) secara otomatis setiap kali WiFi berhasil terhubung.
- **Serial Monitor Output-Only (115200 baud):**
  - Hanya menampilkan log operasional dan ringkasan status berkala setiap 30 detik (tanpa input interaktif).

---

## 2. Pemetaan Pin GPIO

| Perangkat / Fungsi | Variabel (`pins.h`) | GPIO | Mode / Catatan |
|---|---|---:|---|
| Valve Lahan 1 | `relay1` | `13` | Output, Active-HIGH |
| Valve Lahan 2 | `relay2` | `12` | Output, Active-HIGH |
| Valve Lahan 3 | `relay3` | `11` | Output, Active-HIGH |
| Valve Air + Pompa | `relay4` | `10` | Output, Active-HIGH |
| Valve Pupuk + Pompa | `relay5` | `3` | Output, Active-HIGH (modul relay tambahan) |
| Selector Mode Lahan 1 | `led1` | `21` | `INPUT_PULLUP` (`LOW` = AUTO, `HIGH` = MANUAL) |
| Selector Mode Lahan 2 | `led2` | `47` | `INPUT_PULLUP` (`LOW` = AUTO, `HIGH` = MANUAL) |
| Selector Mode Lahan 3 | `led3` | `48` | `INPUT_PULLUP` (`LOW` = AUTO, `HIGH` = MANUAL) |
| Buzzer | `buzzer` | `38` | Output PWM (`tone`) |
| I2C SDA (RTC DS3231) | `i2cSda` | `8` | I2C Bus |
| I2C SCL (RTC DS3231) | `i2cScl` | `9` | I2C Bus |
| GPS UART RX / TX | `gpsRx` / `gpsTx` | `17` / `18` | Diagnostik opsional (9600 bps) |
| RS485 NPK RX / TX | `rs485Rx` / `rs485Tx` | `2` / `1` | Diagnostik opsional (4800 bps) |
| Ultrasonic 1 TRIG / ECHO | `ultrasonic1Trigger` / `Echo` | `36` / `37` | Diagnostik opsional |
| Ultrasonic 2 TRIG / ECHO | `ultrasonic2Trigger` / `Echo` | `16` / `15` | Diagnostik opsional |
| Soil 1, Soil 2, DHT22, LED 4 | `soil1`, `soil2`, `dht22`, `led4` | `4`, `5`, `35`, `45` | **Tidak digunakan** pada versi ini |

---

## 3. Indikator Buzzer (`GPIO 38`)

| Pola Bunyi | Durasi / Jeda | Arti |
|---|---|---|
| **Beep 2 kali** | `150 ms ON`, `150 ms OFF` | WiFiManager sedang broadcasting AP (`Bitanic-Smart-Irrigation`) menunggu konfigurasi WiFi |
| **Bunyi panjang 1 kali** | `2000 ms ON` | WiFi berhasil terhubung ke router (diikuti sinkronisasi RTC NTP) |
| **Bunyi sedang 1 kali** | `1000 ms ON` | Pompa & valve sumber (`AIR` atau `PUPUK`) mulai menyala |
| **Flip-flop 3 kali** | `250 ms ON`, `250 ms OFF` (3x) | Peringatan: RTC DS3231 tidak terbaca setelah 10 detik alat menyala |

---

## 4. Topic MQTT

| Topic | Arah | Fungsi |
|---|---|---|
| `plant/status` | Publish | Status perangkat (`connectivity`, `rtc_valid`, `pump_state`, `active_source`, `active_valve`, `controller_state`, `land_modes`) |
| `plant/schedule/update` | Subscribe | Menerima paket jadwal baru (`action: "replace_all"`) |
| `plant/schedule/ack` | Publish | Mengirim ACK handshake (`RECEIVED`, `COMMITTED`, `STORED_PENDING_APPLY`, `REJECTED`, `FAILED`) |
| `plant/schedule/status` | Publish | Melaporkan revision dan jumlah jadwal aktif di NVS |
| `plant/schedule/request` | Subscribe | Meminta perangkat mempublish ulang `plant/schedule/status` |
| `plant/control/valve` | Subscribe | Perintah kontrol manual penyiraman (`valve_id`, `duration_seconds`, `pump_id`, atau `action: "stop"`) |
| `plant/control/pump` | Subscribe | Perintah kontrol sumber/pompa |
| `plant/control/mode` | Subscribe | Topic kontrol mode |
| `plant/event` | Publish | Log kejadian sistem |

---

## 5. Struktur Proyek

```text
├── platformio.ini
└── src/
    ├── main.cpp
    ├── config/
    │   ├── config.h
    │   └── pins.h
    ├── hardware/
    │   ├── gpio.h / gpio.cpp
    │   ├── pump.h / pump.cpp
    │   ├── rtc.h / rtc.cpp
    │   ├── sensors_diag.h / sensors_diag.cpp
    │   └── valve.h / valve.cpp
    ├── storage/
    │   └── schedule_storage.h / schedule_storage.cpp
    ├── control/
    │   ├── irrigation.h / irrigation.cpp
    │   ├── safety.h / safety.cpp
    │   └── scheduler.h / scheduler.cpp
    ├── network/
    │   ├── mqtt_client.h / mqtt_client.cpp
    │   ├── mqtt_topics.h
    │   └── wifi_manager.h / wifi_manager.cpp
    ├── tasks/
    │   ├── core0_network.h / core0_network.cpp
    │   └── core1_control.h / core1_control.cpp
    └── debug/
        └── serial_monitor.h / serial_monitor.cpp
```

---

## 6. Konfigurasi & Build (PlatformIO)

1. Sesuaikan alamat broker, port, dan kredensial MQTT (serta `kDeviceId` jika diperlukan) pada `src/config/config.h` sebelum deployment.
2. Build firmware:
   ```bash
   pio run
   ```
3. Upload ke board ESP32-S3:
   ```bash
   pio run -t upload
   ```
4. Pantau output log pada baud rate `115200`:
   ```bash
   pio device monitor -b 115200
   ```
