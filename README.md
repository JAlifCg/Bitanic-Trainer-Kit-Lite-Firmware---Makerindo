# Bitanic Trainer Kit Lite — Smart Irrigation Firmware (ESP32-S3)

Firmware **Smart Irrigation System** berbasis **ESP32-S3** dengan arsitektur **dual-core FreeRTOS** dan prinsip **offline-first**. Perangkat menjalankan jadwal penyiraman lokal menggunakan **RTC DS3231** dan memori **NVS (`Preferences`)** tanpa bergantung pada koneksi internet, serta mendukung monitoring, kontrol jarak jauh, dan pembaruan jadwal melalui **WiFiManager** dan **MQTT Private Broker**.

---

## Fitur Utama

- **Arsitektur Dual-Core Terpisah:**
  - **Core 1 (`Core1Control`):** Menjalankan scheduler lokal, state machine penyiraman, interlock keselamatan, dan pengendalian seluruh GPIO relay secara eksklusif.
  - **Core 0 (`Core0Network`):** Menangani WiFiManager, auto-reconnect WiFi, koneksi MQTT, dan validasi payload jaringan. Perintah dikirim ke Core 1 melalui FreeRTOS Queue (tidak pernah mengubah GPIO secara langsung).
- **Offline-First & Penyimpanan Atomik NVS:**
  - Jadwal tersimpan di NVS dengan skema dual-slot (`slot_a` / `slot_b`), verifikasi readback, checksum CRC32, dan pencegahan eksekusi ganda harian.
- **Handshake Update Jadwal MQTT:**
  - Mendukung status transaksi aplikasi: `RECEIVED` → `COMMITTED` / `STORED_PENDING_APPLY` / `REJECTED` / `FAILED` beserta pengecekan idempotency `message_id` dan `revision`.
- **Interlock Penyiraman & Selector Panel Auto/Manual:**
  - Hanya 1 valve lahan yang boleh aktif dalam satu waktu.
  - Jeda interlock **1 detik** saat mulai (buka valve lahan lebih dulu → tunggu 1 detik → nyalakan valve sumber air/pupuk + pompa) dan saat berhenti (matikan valve sumber/pompa lebih dulu → tunggu 1 detik → tutup valve lahan).
  - Interlock hardware input (`INPUT_PULLUP`) pada pin `LED 1–3` untuk memastikan setiap lahan hanya bisa disiram jika panel berada pada mode **AUTO** (`LOW`).

---

## Pemetaan Pin GPIO (`src/config/pins.h`)

| Perangkat | Variabel | GPIO | Fungsi / Keterangan |
|---|---|---:|---|
| Valve Lahan 1 | `pins::relay1` | `13` | Output Relay 1 (Active-HIGH) |
| Valve Lahan 2 | `pins::relay2` | `12` | Output Relay 2 (Active-HIGH) |
| Valve Lahan 3 | `pins::relay3` | `11` | Output Relay 3 (Active-HIGH) |
| Valve Air + Pompa | `pins::relay4` | `10` | Output Relay 4 (Active-HIGH, hardware-coupled ke pompa) |
| Valve Pupuk + Pompa | `pins::relay5` | `3` | Output Relay 5 (Active-HIGH, modul relay tambahan) |
| Selector Lahan 1 | `pins::led1` | `21` | `INPUT_PULLUP` (`LOW` = AUTO, `HIGH` = MANUAL) |
| Selector Lahan 2 | `pins::led2` | `47` | `INPUT_PULLUP` (`LOW` = AUTO, `HIGH` = MANUAL) |
| Selector Lahan 3 | `pins::led3` | `48` | `INPUT_PULLUP` (`LOW` = AUTO, `HIGH` = MANUAL) |
| Buzzer | `pins::buzzer` | `38` | Indikator audio non-blocking (`2 kHz`) |
| I2C SDA / SCL | `pins::i2cSda` / `i2cScl` | `8` / `9` | RTC DS3231 |
| GPS UART RX / TX | `pins::gpsRx` / `gpsTx` | `17` / `18` | Diagnostik UART GPS (9600 baud) |
| RS485 UART RX / TX | `pins::rs485Rx` / `rs485Tx` | `2` / `1` | Diagnostik Sensor NPK 7-in-1 (4800 baud) |
| Ultrasonic 1 TRIG / ECHO | `pins::ultrasonic1Trigger` / `Echo` | `36` / `37` | Diagnostik Ultrasonic 1 |
| Ultrasonic 2 TRIG / ECHO | `pins::ultrasonic2Trigger` / `Echo` | `16` / `15` | Diagnostik Ultrasonic 2 |
| Soil 1, Soil 2, DHT22, LED 4 | `soil1`, `soil2`, `dht22`, `led4` | `4`, `5`, `35`, `45` | *Tidak digunakan pada firmware versi ini* |

---

## Indikator Buzzer (`GPIO 38`)

| Pola Bunyi | Durasi / Jeda | Kondisi / Arti |
|---|---|---|
| **Beep 2 kali** | `150 ms ON`, `150 ms OFF` | **WiFiManager AP Broadcasting** (`Bitanic-Smart-Irrigation`) aktif menunggu konfigurasi WiFi. |
| **Bunyi panjang 1 kali** | `2000 ms ON` | **WiFi berhasil terhubung** (diikuti sinkronisasi RTC dari NTP UTC+7). |
| **Bunyi sedang 1 kali** | `1000 ms ON` | **Pompa & valve sumber (`AIR`/`PUPUK`) menyala** setelah jeda interlock 1 detik selesai. |
| **Flip-flop 3 kali** | `250 ms ON`, `250 ms OFF` (3x) | **RTC DS3231 tidak terbaca** setelah 10 detik perangkat menyala (scheduler otomatis dinonaktifkan sampai RTC valid). |

---

## Topik MQTT (`src/network/mqtt_topics.h`)

| Topic | Arah | Fungsi |
|---|---|---|
| `plant/status` | Publish | Status perangkat (`connectivity`, `rtc_valid`, `pump_state`, `active_source`, `active_valve`, `controller_state`, `land_modes`) |
| `plant/schedule/update` | Subscribe | Menerima paket jadwal (`action: "replace_all"`) |
| `plant/schedule/ack` | Publish | Mengirim ACK transaksi (`RECEIVED`, `COMMITTED`, `STORED_PENDING_APPLY`, `REJECTED`, `FAILED`) |
| `plant/schedule/status` | Publish | Melaporkan revision dan jumlah jadwal aktif |
| `plant/schedule/request` | Subscribe | Permintaan sinkronisasi status jadwal dari web/backend |
| `plant/control/pump` | Subscribe | Kontrol pompa/sumber penyiraman |
| `plant/control/valve` | Subscribe | Kontrol manual penyiraman lahan (`valve_id`, `duration_seconds`, `pump_id`, atau `action: "stop"`) |
| `plant/control/mode` | Subscribe | Topic kontrol mode |
| `plant/event` | Publish | Log kejadian / penolakan perintah |

---

## Struktur Direktori

```text
├── platformio.ini
└── src/
    ├── main.cpp
    ├── config/
    │   ├── config.h
    │   └── pins.h
    ├── hardware/
    │   ├── gpio.cpp / .h
    │   ├── pump.cpp / .h
    │   ├── rtc.cpp / .h
    │   ├── sensors_diag.cpp / .h
    │   └── valve.cpp / .h
    ├── storage/
    │   └── schedule_storage.cpp / .h
    ├── control/
    │   ├── irrigation.cpp / .h
    │   ├── safety.cpp / .h
    │   └── scheduler.cpp / .h
    ├── network/
    │   ├── mqtt_client.cpp / .h
    │   ├── mqtt_topics.h
    │   └── wifi_manager.cpp / .h
    ├── tasks/
    │   ├── core0_network.cpp / .h
    │   └── core1_control.cpp / .h
    └── debug/
        └── serial_monitor.cpp / .h
```

---

## Build & Upload (PlatformIO)

1. Sesuaikan `kDeviceId`, `kMqttBrokerHost`, `kMqttBrokerPort`, serta kredensial broker di `src/config/config.h`.
2. Build firmware:
   ```bash
   pio run
   ```
3. Upload ke board ESP32-S3:
   ```bash
   pio run -t upload
   ```
4. Pantau output diagnostik (output-only, `115200` baud):
   ```bash
   pio device monitor
   ```
