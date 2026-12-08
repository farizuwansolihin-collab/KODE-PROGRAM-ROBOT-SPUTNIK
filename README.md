# 🚀 SPUTNIK — Sistem Robotika & Telemetri IoT (Team 23)

Sistem robot beroda berbasis dual-mikrokontroler (**ESP32** & **ESP32-CAM**) yang dirancang untuk misi pemantauan visual *real-time*, deteksi titik panas (*hotspot* suhu $\ge 45.0^\circ\text{C}$), kendali lengan & capit (*gripper*), pencatatan data otomatis ke MicroSD, serta sinkronisasi **Hybrid Cloud Firebase** (Server Pribadi & Server Dosen)[cite: 1, 2].

---

## 🏗️ Arsitektur Sistem

Sistem ini terbagi menjadi dua subsistem independen yang bekerja paralel:

1. **Subsistem Kontrol & Telemetri (ESP32 Utama):**
   * **Core 0 (FreeRTOS Task):** Menangani komunikasi HTTPS ke dua server Firebase Realtime Database (membaca perintah kendali `/control.json`, mengirim telemetri sensor `/telemetry.json`, serta melaporkan status *hotspot* suhu ke server dosen & pribadi).
   * **Core 1 (Main Loop):** Mengendalikan motor DC via driver L298N, menggerakkan 2 motor servo (lengan & capit), membaca sensor suhu inframerah MLX90614, menyinkronkan waktu RTC DS3231 via NTP, dan menyimpan log ke MicroSD (`/data_robot.csv`).
2. **Subsistem Kamera & Live Stream (AI Thinker ESP32-CAM):**
   * Berjalan dalam mode **Standalone Access Point (AP)** berkecepatan tinggi (802.11n HT20) dengan *triple-buffering* PSRAM dan validasi *frame* JPEG (SOI/EOI) untuk menghasilkan *streaming* MJPEG rendah latensi serta anti-kedip (*anti-blink*)[cite: 1].

---

## 🛠️ Spesifikasi Perangkat Keras & Pinout

### 1. ESP32 Utama (Kontrol, Sensor & Logger)

| Komponen | Pin ESP32 | Keterangan |
| :--- | :--- | :--- |
| **Motor Kiri (L298N)** | `GPIO 14` (ENA), `GPIO 27` (IN1), `GPIO 26` (IN2) | PWM Channel 14 (1 kHz, 8-bit) |
| **Motor Kanan (L298N)** | `GPIO 32` (ENB), `GPIO 25` (IN3), `GPIO 33` (IN4) | PWM Channel 15 (1 kHz, 8-bit) |
| **Servo Lengan** | `GPIO 16` | Rentang sudut $0^\circ - 180^\circ$ (Default: $90^\circ$) |
| **Servo Capit (Gripper)** | `GPIO 17` | Rentang sudut $20^\circ - 90^\circ$ (Default: $20^\circ$) |
| **Sensor Suhu MLX90614** | `GPIO 21` (SDA), `GPIO 22` (SCL) | Bus I2C (Suhu Objek & Ambient) |
| **RTC DS3231** | `GPIO 21` (SDA), `GPIO 22` (SCL) | Bus I2C (Auto-sync NTP WIB / UTC+7) |
| **Modul MicroSD** | `GPIO 5` (CS), `GPIO 18` (SCK), `GPIO 19` (MISO), `GPIO 23` (MOSI) | Bus SPI (4 MHz), file `/data_robot.csv` |[cite: 2]

### 2. AI Thinker ESP32-CAM (OV2640)

| Fungsi | Pin GPIO | Keterangan |
| :--- | :--- | :--- |
| **Kamera OV2640** | Standar AI Thinker (`PWDN: 32`, `XCLK: 0`, `SIOD: 26`, `SIOC: 27`, dll.) | Frekuensi XCLK 20 MHz, Triple Buffer PSRAM |
| **Lampu Flash LED** | `GPIO 4` | Dapat dikontrol dari Web Dashboard |[cite: 1]

---

## ⚙️ Pengaturan Kompilasi (Arduino IDE / PlatformIO)

### Board 1: ESP32 Dev Module (Robot Utama)
* **Board:** `ESP32 Dev Module`
* **Library Wajib:**
  * `WiFiManager` by tzapu
  * `Adafruit MLX90614 Library`
  * `RTClib` by Adafruit
  * `ESP32Servo`[cite: 2]

### Board 2: AI Thinker ESP32-CAM
* **Board:** `AI Thinker ESP32-CAM`
* **PSRAM:** `Enabled` *(Wajib aktif untuk triple-buffering)*
* **CPU Frequency:** `240MHz (WiFi/BT)`[cite: 1]

---

## 🌐 Konfigurasi Jaringan & Cloud

### 1. Koneksi WiFi & Firebase (ESP32 Utama)
* **Portal Konfigurasi Awal (WiFiManager):**
  * **SSID:** `SPUTNIK`
  * **Password:** `IZINDULU`
  * Jika belum terhubung ke router/hotspot internet, sambungkan HP ke WiFi di atas untuk memasukkan kredensial WiFi[cite: 2].
* **Endpoint Firebase Realtime Database:**
  * **Server Pribadi (HUD / Telemetry / Control):** `.../missions/team23` (`/control.json` & `/telemetry.json`)
  * **Server Dosen (Pelaporan Hotspot):** `.../missions/team23.json`
  * **Ambang Batas Otomatis (`AUTO_HOTSPOT`):** Jika suhu objek MLX90614 $\ge 45.0^\circ\text{C}$, sistem otomatis mengirim `{"hotspot": true}` ke kedua server Firebase[cite: 2].

### 2. Live Camera Dashboard (ESP32-CAM)
* **SSID Hotspot Kamera:** `ESP32camsputnik`
* **Password WiFi:** `12345678`
* **Alamat Web Dashboard:** `http://192.168.4.1` atau `http://esp32cam.local`
* **URL Raw MJPEG Stream:** `http://192.168.4.1:81/stream`
* **Fitur Dashboard:** Pilihan resolusi (`QVGA`, `CIF`, `VGA`, `SVGA`), pengatur kompresi JPEG, rotasi layar ($0^\circ/90^\circ/180^\circ/270^\circ$), *flip/mirror* sensor, *capture* foto langsung, kontrol LED Flash, dan *auto-reconnect*[cite: 1].

---

## 🕹️ Protokol Kendali & Perintah

### 1. Payload Firebase (`/control.json`)
ESP32 melakukan *polling* setiap `150 ms` dengan format JSON berikut:
```json
{
  "dir": "ATAS",
  "pwm": 180,
  "arm": 90,
  "grip": 20,
  "wifi_reset": false
}