# Bitanic Firmware — Panduan Integrasi Hardware ↔ Software (Web LMS)

Direktori ini berisi firmware resmi untuk **Trainer Kit Bitanic (ESP32-S3)** yang sudah disesuaikan penuh dengan arsitektur **Web LMS Bitanic** (Laravel 12 + MQTT Broker + Real-time WebSocket/Polling).

Sub-proyek aktif:
- [`trainer-kit-lite/`](trainer-kit-lite/) — Firmware produksi ESP32-S3 (PlatformIO / Arduino, Dual-Core FreeRTOS, Offline-First RTC Scheduler + MQTT Sync).

---

## 1. Status Kesiapan Integrasi Saat Ini

Secara **logika, pemetaan pin, topik MQTT, dan payload JSON**, firmware di `trainer-kit-lite/` **sudah sinkron dengan backend & frontend Web Bitanic** (NPK 7-in-1 RS485, DHT22 Udara, Ultrasonic 1 & 2 Tandon, 5 Relay Air/Pupuk POC, 3 Saklar Panel Auto/Manual, Buzzer Alert, dan MakerindoWiFiManager).

**Hal yang wajib disiapkan sebelum *flashing* ke unit fisik:**
1. **Identitas Perangkat (`kDeviceId`)**: Ubah `kDeviceId` di [`trainer-kit-lite/src/config/config.h`](trainer-kit-lite/src/config/config.h) agar **sama persis** dengan `serial_number` / `code` unit di Web LMS Bitanic (misal `TK-S2-01`).
2. **Kredensial Broker MQTT**: Isi `kMqttBrokerHost`, `kMqttBrokerPort`, `kMqttUsername`, dan `kMqttPassword` di `config.h` sesuai broker MQTT yang dipakai server Web.
3. **Kompilasi & Uji Hardware-in-Loop**: Build & upload menggunakan **PlatformIO** (VS Code PlatformIO IDE atau `pio run -t upload`) dan verifikasi pembacaan sensor + gerak relay fisik.
4. **Konfigurasi WiFi Awal**: Saat pertama kali menyala tanpa WiFi tersimpan, ESP32 otomatis membuka Access Point **`Bitanic-Smart-Irrigation`** (via `MakerindoWiFiManager`) untuk mengisi SSID & password WiFi sekolah/lab.

---

## 2. Arsitektur Koneksi Hardware ↔ Web

```mermaid
flowchart LR
    subgraph ESP32["ESP32-S3 (trainer-kit-lite)"]
        C1["Core 1: Kontrol & Safety\n- RTC DS3231 + NVS Jadwal\n- Interlock Valve & Pompa\n- Saklar Panel Lahan 1-3\n- Buzzer Alert"]
        C0["Core 0: Jaringan\n- MakerindoWiFiManager\n- MQTT Client (PubSubClient)"]
        SENS["Sensor:\n- RS485 NPK 7-in-1\n- DHT22 (GPIO 35)\n- Ultrasonic 1 & 2"]
        SENS --> C0
        C1 <--> C0
    end

    BROKER["MQTT Broker\n(Port 1883)"]
    WEB["Web LMS Bitanic\n(php artisan mqtt:listen\n& Controller/Actions)"]
    UI["UI Web & Layar Kiosk\n- /iot-monitoring\n- /irrigation\n- /display/{device}"]

    C0 <-->|"bitanic/units/{serial}/*"| BROKER
    BROKER <-->|"Subscribe & Publish"| WEB
    WEB <-->|"Echo / Polling"| UI
```

---

## 3. Pemetaan Pin Fisik ESP32-S3 (`src/config/pins.h`)

### A. Aktuator & Indikator
| Komponen | GPIO | Logika | Fungsi di Sistem |
|---|---:|---|---|
| `relay1` | `13` | Active-HIGH | Valve Lahan 1 (Media 1) |
| `relay2` | `12` | Active-HIGH | Valve Lahan 2 (Media 2) |
| `relay3` | `11` | Active-HIGH | Valve Lahan 3 (Media 3) |
| `relay4` | `10` | Active-HIGH | Pompa & Valve **Air Bersih** (`pump_id: 1`) |
| `relay5` | `3` | Active-HIGH | Pompa & Valve **Pupuk Cair POC** (`pump_id: 2`) |
| `led1` (Mode Lahan 1) | `21` | `INPUT_PULLUP` | `LOW` = AUTO (Web & Jadwal aktif), `HIGH` = MANUAL/OFF (Web diblokir) |
| `led2` (Mode Lahan 2) | `47` | `INPUT_PULLUP` | `LOW` = AUTO, `HIGH` = MANUAL/OFF |
| `led3` (Mode Lahan 3) | `48` | `INPUT_PULLUP` | `LOW` = AUTO, `HIGH` = MANUAL/OFF |
| `buzzer` | `38` | `tone()` / `LOW` | 1s saat irigasi mulai; 3x flip-flop jika RTC error 10s; 5x flip-flop jika MQTT putus 10s |

### B. Sensor & Periferal
| Komponen | GPIO | Protokol / Library | Keterangan |
|---|---|---|---|
| RS485 NPK 7-in-1 | RX `2`, TX `1` | Modbus RTU `4800` baud | pH, EC, Kelembapan Tanah, Suhu Tanah, N, P, K |
| DHT22 (Udara) | `35` | Single-wire (`DHT22`) | Suhu Udara (`air_temperature`) & Kelembapan Udara (`air_humidity`) |
| Ultrasonic 1 | Trig `36`, Echo `37` | Pulse `HC-SR04` | Jarak permukaan **Tandon Air Bersih** (`water_distance_cm`) |
| Ultrasonic 2 | Trig `16`, Echo `15` | Pulse `HC-SR04` | Jarak permukaan **Tandon Pupuk POC** (`fertilizer_distance_cm`) |
| RTC DS3231 | SDA `8`, SCL `9` | I2C (`RTClib`) | Waktu offline untuk eksekusi jadwal mandiri |

### C. Pin Cadangan (*Unused* di Versi Ini)
- `soil1` (`GPIO 4`), `soil2` (`GPIO 5`): Sensor kelembapan tanah analog lama (digantikan NPK RS485).
- `led4` (`GPIO 45`): Tersedia untuk indikator tambahan bila diperlukan.
- `gpsRx` (`GPIO 17`), `gpsTx` (`GPIO 18`): Serial GPS `9600` baud (baru tersedia diagnostik serial).

---

## 4. Kontrak Topik & Payload MQTT (`bitanic/units/{serial_number}/*`)

Prefix topik default adalah `bitanic` dan `{serial_number}` mengikuti `config::kDeviceId`.

| Topik | Arah | Retain | Fungsi & Field Utama |
|---|---|---|---|
| `.../status` | ESP32 → Web | Ya | Heartbeat tiap 15s + **publish instan** saat saklar `led1..3` berubah. Berisi `status` (`online`/`offline` via LWT), `drawer_switch_modes` (`"1":"auto"/"manual"`), `relays_state`, `pump_state`, `active_valve`, `rtc_valid`. |
| `.../telemetry` | ESP32 → Web | Tidak | Dikirim tiap 10s (sensor dibaca **independen**): NPK tanah (`ph`, `humidity`, `ec`, `temperature`, `nitrogen`, `phosphorus`, `potassium`), DHT22 (`air_temperature`, `air_humidity`), Ultrasonic (`water_distance_cm`, `fertilizer_distance_cm`), dan `media_slot`. |
| `.../command` | Web → ESP32 | Tidak | Perintah siram/pupuk manual dari Web/Kiosk: `command_id`, `media_slot` (`1..3`), `pump_id` (`1` Air / `2` Pupuk POC), `duration_sec`, `action` (`start`/`stop`). |
| `.../ack` | ESP32 → Web | Tidak | Konfirmasi eksekusi command ke Web (`command_id`, `ok`, `state`, `reason`, `relays_state`, `drawer_switch_modes`). |
| `.../schedule/update` | Web → ESP32 | Tidak | Sinkronisasi jadwal otomatis (Air / Pupuk POC) ke NVS ESP32 agar tetap jalan walau internet mati. |
| `.../schedule/ack` | ESP32 → Web | Tidak | Konfirmasi penyimpanan jadwal (`COMMITTED` / `REJECTED`). |
| `.../schedule/status` | ESP32 → Web | Ya | Revisi dan jumlah jadwal tersimpan di NVS ESP32. |
| `.../event` | ESP32 → Web | Tidak | Log kejadian lokal (penolakan command, perubahan safety, dll). |

---

## 5. Checklist Uji Integrasi Hardware ↔ Web

1. **Jalankan Listener MQTT di Server Web**:
   ```bash
   php artisan mqtt:listen
   ```
2. **Flash Firmware ke ESP32-S3** (pastikan `kDeviceId` & kredensial MQTT di `config.h` sudah sesuai).
3. **Verifikasi Koneksi**:
   - Serial Monitor (`115200` baud) menampilkan `[MQTT] Terhubung ke broker...`.
   - Status perangkat di Web (`/iot-monitoring` & `/irrigation`) berubah menjadi **Online**.
4. **Uji Saklar Panel Fisik**:
   - Geser saklar Lahan 1–3 ke posisi MANUAL/OFF → tampilan di `/irrigation` dan Kiosk langsung mengunci kontrol web untuk laci tersebut.
5. **Uji Penyiraman & Pemupukan (Mode AUTO)**:
   - Jalankan siram Air (`pump_id: 1`) atau Pupuk POC (`pump_id: 2`) dari Web/Kiosk → Relay Lahan terbuka dulu, lalu 1 detik kemudian Pompa Air/Pupuk menyala (interlock), buzzer bunyi 1 detik, dan status di Web berubah terkonfirmasi ACK.
6. **Uji Sensor**:
   - Nilai NPK 7-in-1 tampil di Grup 1 & 2 (`/iot-monitoring` & Kiosk).
   - Nilai DHT22 tampil di Grup 3 (`Suhu Udara` & `Kelembapan Udara`).
   - Nilai Ultrasonic 1 & 2 tampil di level tandon (`/irrigation`, `/iot-monitoring` Grup 4, dan Kiosk), lalu lakukan **Kalibrasi Tandon** (*Set Penuh/Kosong Sekarang*) di halaman `/irrigation`.
