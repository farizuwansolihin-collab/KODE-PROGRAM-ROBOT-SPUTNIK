# 🚀 GARUDA CLOUD ROBOT — TEAM 23 (SPUTNIK)

Sistem kendali robot IoT berbasis cloud (*Head-Up Display* / HUD) dan pemantauan video *real-time* untuk operasi robot **SPUTNIK (Team 23)**. Proyek ini mengintegrasikan tiga komponen utama:
1. **Web HUD Controller (`index.html`):** Antarmuka kendali jarak jauh berbasis web *single-file* yang responsif.
2. **Firmware ESP32 Utama (Robot & Telemetri):** Pengendali motor L298N, lengan & capit servo, sensor suhu inframerah MLX90614, RTC DS3231, *data logger* MicroSD, serta sinkronisasi dua arah dengan **Firebase Realtime Database**.
3. **Firmware ESP32-CAM (`ESP32camsputnik`):** Server *streaming* video MJPEG berlatensi rendah dan pengendali lampu *flash* via REST API.

---

## 🏗️ Arsitektur Sistem

```text
+-----------------------+       REST API (PATCH/GET)       +-------------------------------+
|   Web HUD (Browser)   | <------------------------------> |  Firebase Realtime Database   |
|  Laptop / Smartphone  |                                  |  (Server Pribadi & Evaluasi)  |
+-----------------------+                                  +-------------------------------+
            |                                                              ^
            | HTTP Stream (:81) & Control (:80)                            | HTTPS Worker (Core 0)
            v                                                              v
+-----------------------+                                  +-------------------------------+
|       ESP32-CAM       |                                  |      ESP32 Main Controller    |
| (MJPEG Video & Flash) |                                  | (Motor, Servo, MLX90614, SD)  |
+-----------------------+                                  +-------------------------------+
```

---

## ✨ Fitur Utama

### 1. Web HUD Controller (`index.html`)
* **Kendali Navigasi & PWM:** Tombol sentuh dan dukungan *keyboard* (`W/A/S/D` atau panah) dengan pengaturan kecepatan PWM (`0–255`), tombol *preset* cepat (`100`, `180`, `255`), serta **Emergency Stop** (`Spasi`).
* **Kontrol Servo + Visualisasi SVG:** Pengaturan sudut **Bracket/Lengan** (`0°–180°`) dan **Capit/Gripper** (`20°–90°`) lengkap dengan ilustrasi vektor interaktif yang bergerak secara *real-time*.
* **Telemetri & Peringatan Hotspot:** Menampilkan waktu RTC, suhu lingkungan (*ambient*), suhu objek IR dengan alarm visual otomatis saat suhu $\ge 45^\circ\text{C}$, serta status penyimpanan MicroSD.
* **Manajemen WiFi Jarak Jauh:** Tombol untuk mengirim sinyal *reset* WiFiManager ke ESP32 utama tanpa perlu menekan tombol fisik.

### 2. Firmware ESP32 Utama (Robot & Telemetri)
* **Arsitektur Dual-Core FreeRTOS:**
  * **Core 0 (`taskFirebase`):** Menangani koneksi HTTPS ke **Firebase Pribadi** (baca `/control.json` tiap 150ms & kirim `/telemetry.json` tiap 1000ms) serta pelaporan otomatis status `hotspot` ke **Firebase Dosen** dan **Firebase Pribadi**.
  * **Core 1 (`loop`):** Menangani kendali PWM motor, pergerakan servo, pembacaan sensor suhu, *failsafe* motor otomatis (*timeout* 8 detik), serta pencatatan log ke MicroSD (`/data_robot.csv`).
* **Auto-Hotspot Detection:** Otomatis mendeteksi suhu objek $\ge 45.0^\circ\text{C}$ melalui sensor MLX90614 dan langsung mengirimkan laporan `hotspot: true` ke kedua server Firebase.
* **Sinkronisasi Waktu NTP & RTC DS3231:** Otomatis menyelaraskan waktu RTC dengan server NTP (WIB / UTC+7) saat terhubung ke internet.
* **WiFiManager Portal:** Membuka *Access Point* konfigurasi dengan SSID **`SPUTNIK`** (Password: **`IZINDULU`**) apabila jaringan WiFi belum dikonfigurasi.

### 3. Firmware ESP32-CAM (AI-Thinker)
* **MJPEG Streaming Port 81 (`/stream`):** *Streaming* video berlatensi rendah menggunakan `esp_http_server` dengan optimasi `TCP_NODELAY`, validasi *frame* JPEG, dukungan PSRAM, dan *mutex* kamera (`cameraMutex`).
* **REST API Port 80 (CORS Aktif):**
  * `GET /status` — Cek resolusi (*framesize*), kualitas JPEG, status *flip/mirror*, status *flash*, SSID, IP, dan jumlah klien.
  * `GET /control?var=<param>&val=<nilai>` — Ubah `framesize` (`0–13`), `quality` (`10–28`), `vflip` (`0/1`), dan `hmirror` (`0/1`).
  * `GET /flash?state=<0|1>` — Nyalakan atau matikan LED Flash (`GPIO 4`).
  * `GET /capture` — Ambil foto tunggal berformat JPEG.
  * `GET /resetwifi` — Hapus pengaturan WiFiManager dan *restart* modul.
* **Akses Lokal & Fallback AP:** Mendukung mDNS **`http://esp32cam.local`** serta mode *fallback* Access Point **`ESP32camsputnik`** (Password: **`12345678`**) pada IP `192.168.4.1`.

---

## 🔌 Pemetaan Pin Perangkat Keras (Pinout)

### A. ESP32 Utama (Kontrol Robot & Sensor)

| Modul / Komponen | Pin / Keterangan | Fungsi |
| :--- | :--- | :--- |
| **Motor Driver L298N (Kiri/A)** | `ENA: GPIO 14`, `IN1: GPIO 27`, `IN2: GPIO 26` | PWM Channel 14 & Arah Motor A |
| **Motor Driver L298N (Kanan/B)** | `ENB: GPIO 32`, `IN3: GPIO 25`, `IN4: GPIO 33` | PWM Channel 15 & Arah Motor B |
| **Servo Bracket (Lengan)** | `GPIO 16` | Sudut `0° – 180°` (Default: `90°`) |
| **Servo Capit (Gripper)** | `GPIO 17` | Sudut `20° – 90°` (Default: `20°`) |
| **MLX90614 & RTC DS3231** | `SDA: GPIO 21`, `SCL: GPIO 22` | Komunikasi I2C Sensor Suhu & Waktu |
| **Modul MicroSD (SPI)** | `CS: GPIO 5`, `SCK: GPIO 18`, `MISO: GPIO 19`, `MOSI: GPIO 23` | Penyimpanan log `/data_robot.csv` |

### B. ESP32-CAM (AI-Thinker)

| Fungsi | GPIO | Fungsi | GPIO |
| :--- | :--- | :--- | :--- |
| **LED Flash** | `GPIO 4` | **XCLK / PCLK** | `GPIO 0` / `GPIO 22` |
| **PWDN / RESET** | `GPIO 32` / `-1` | **VSYNC / HREF** | `GPIO 25` / `GPIO 23` |
| **SIOD (SDA) / SIOC (SCL)** | `GPIO 26` / `GPIO 27` | **Data Pin (Y2 – Y9)** | `5, 18, 19, 21, 36, 39, 34, 35` |

---

## 📦 Pustaka (Library) Arduino yang Dibutuhkan

Pastikan pustaka berikut telah terpasang di Arduino IDE / PlatformIO sebelum mengunggah kode ke papan ESP32:
1. **WiFiManager** oleh *tzapu*
2. **Adafruit MLX90614 Library** oleh *Adafruit*
3. **RTClib** oleh *Adafruit*
4. **ESP32Servo** oleh *Kevin Harrington*
5. *Board Package:* **esp32** oleh *Espressif Systems* (Kompatibel dengan Core 2.x maupun Core 3.x)

---

## 🛠️ Struktur Data Firebase Realtime Database

Data disinkronkan pada node `missions/team23`:

```json
{
  "missions": {
    "team23": {
      "hotspot": false,
      "control": {
        "dir": "S",
        "pwm": 180,
        "arm": 90,
        "grip": 20,
        "seq": 1,
        "wifi_reset": false
      },
      "telemetry": {
        "date": "09/12/2026",
        "time": "09:52:00",
        "amb": 29.45,
        "obj": 32.10,
        "sd": true,
        "file": "/data_robot.csv",
        "rows": 124
      }
    }
  }
}
```

---

## 🚀 Panduan Menjalankan Sistem

1. **Konfigurasi Jaringan ESP32 Utama:**
   * Nyalakan ESP32 utama. Jika belum terhubung ke WiFi, sambungkan ponsel ke AP **`SPUTNIK`** (password: **`IZINDULU`**) dan pilih jaringan WiFi/hotspot yang tersedia.
   * Perintah debugging via Serial Monitor (`115200 baud`): `?` (cek status), `K` (kirim hotspot `true`), `N` (kirim hotspot `false`), `A<sudut>` (gerak lengan), `C<sudut>` (gerak capit), `W` (reset WiFiManager).
2. **Konfigurasi Jaringan ESP32-CAM:**
   * Nyalakan ESP32-CAM. Hubungkan ke AP **`ESP32camsputnik`** (password: **`12345678`**) untuk mengatur koneksi WiFi, atau akses langsung stream melalui `http://<IP_ESP32CAM>:81/stream` (`http://esp32cam.local:81/stream`).
3. **Buka Web HUD:**
   * Buka `index.html` di peramban (atau melalui GitHub Pages/Netlify), masukkan nama node tim (`team23`), lalu klik **Connect Server**.