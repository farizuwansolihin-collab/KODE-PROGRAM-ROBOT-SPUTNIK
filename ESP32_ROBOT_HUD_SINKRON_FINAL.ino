#include <Arduino.h>
#include <WiFi.h>
#include <WiFiManager.h> // Install: "WiFiManager" by tzapu
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <Wire.h>
#include <SPI.h>
#include <SD.h>
#include <Adafruit_MLX90614.h>
#include <RTClib.h>
#include <ESP32Servo.h>
#include <time.h>


const char* AP_NAME = "SPUTNIK";
const char* AP_PASS = "IZINDULU";


const char* FIREBASE_PRIBADI_URL =
  "https://garuda-hud-team23-default-rtdb.asia-southeast1.firebasedatabase.app/missions/team23";


const char* FIREBASE_DOSEN_URL =
  "https://garudaoperationiot-default-rtdb.asia-southeast1.firebasedatabase.app/missions/team23.json";


#define AUTO_HOTSPOT 1
const float SUHU_HOTSPOT = 45.0;

const int           FB_MAX_COBA      = 5;
const unsigned long FB_JEDA_ULANG    = 1500;
const unsigned long FB_POLL_MS       = 150;  // Interval baca perintah /control.json
const unsigned long FB_TELEMETRY_MS  = 1000; // Interval kirim sensor ke /telemetry.json


const int ENA = 14;
const int IN1 = 27;
const int IN2 = 26;

const int IN3 = 25;
const int IN4 = 33;
const int ENB = 32;

#define SERVO_LENGAN_PIN 16
#define SERVO_CAPIT_PIN  17

#define SD_CS   5
#define SD_SCK  18
#define SD_MISO 19
#define SD_MOSI 23


const int START_LENGAN = 90;
const int LENGAN_MIN   = 0;
const int LENGAN_MAX   = 180;

const int START_CAPIT  = 20;
const int CAPIT_MIN    = 20;
const int CAPIT_MAX    = 90;

const int SERVO_MIN_US = 500;
const int SERVO_MAX_US = 2400;

// ==================================================
// PWM MOTOR TERPISAH DI CHANNEL 14 & 15 (CORE 2.x & 3.x)
// ==================================================
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  #define PWM_ATTACH(pin, ch) ledcAttachChannel(pin, 1000, 8, ch)
  #define PWM_WRITE(pin, ch, duty) ledcWrite(pin, duty)
#else
  #define PWM_ATTACH(pin, ch) do { ledcSetup(ch, 1000, 8); ledcAttachPin(pin, ch); } while (0)
  #define PWM_WRITE(pin, ch, duty) ledcWrite(ch, duty)
#endif
#define CH_A 14
#define CH_B 15

void pwmMotor(int a, int b) {
  PWM_WRITE(ENA, CH_A, constrain(a, 0, 255));
  PWM_WRITE(ENB, CH_B, constrain(b, 0, 255));
}


WiFiManager wm;
Adafruit_MLX90614 mlx = Adafruit_MLX90614();
RTC_DS3231 rtc;
Servo servoLengan;
Servo servoCapit;

bool mlxReady = false;
bool rtcReady = false;
bool sdReady  = false;
bool sdTulisGagal = false;
bool ntpSynced    = false;

int motorSpeed = 180;
int angLengan  = START_LENGAN;
int angCapit   = START_CAPIT;
unsigned long lastServoCmdMs = 0;

float lastAmb = NAN;
float lastObj = NAN;

unsigned long lastSensorMillis = 0;
unsigned long lastLogMillis    = 0;
unsigned long lastSdRetry      = 0;
unsigned long lastWifiTry      = 0;
bool wifiWasOK = false;

const unsigned long SENSOR_INTERVAL = 1000;
const unsigned long LOG_INTERVAL    = 1000;
unsigned long logRows = 0;

unsigned long lastMoveMillis = 0;
bool robotMoving = false;
String currentDirection = "STOP";
const unsigned long MOVE_TIMEOUT = 8000;

String rxSer = "";


volatile int  fbMinta      = -1;     // -1 = idle, 0 = kirim false, 1 = kirim true
volatile bool hotspotAda   = false;  // status hotspot terakhir
volatile int  fbStatus     = 0;      // 0 = belum kirim, 1 = berhasil ke server dosen, -1 = gagal
volatile int  fbKodeDosen  = 0;      // kode HTTP server dosen terakhir

portMUX_TYPE cmdMux = portMUX_INITIALIZER_UNLOCKED;
volatile bool fbCmdBaru      = false;
volatile bool fbWifiResetReq = false;
String fbDirCmd              = "S";
int    fbPwmCmd              = 180;
int    fbArmCmd              = START_LENGAN;
int    fbGripCmd             = START_CAPIT;
String lastFbPayload         = "";


String extractJsonString(const String &json, const String &key, const String &defVal) {
  String searchKey = "\"" + key + "\":\"";
  int idx = json.indexOf(searchKey);
  if (idx == -1) return defVal;
  int start = idx + searchKey.length();
  int end = json.indexOf("\"", start);
  if (end == -1) return defVal;
  return json.substring(start, end);
}

int extractJsonInt(const String &json, const String &key, int defVal) {
  String searchKey = "\"" + key + "\":";
  int idx = json.indexOf(searchKey);
  if (idx == -1) return defVal;
  int start = idx + searchKey.length();
  while (start < (int)json.length() && (json[start] == ' ' || json[start] == '\"')) {
    start++;
  }
  int end = start;
  while (end < (int)json.length() && (isDigit(json[end]) || json[end] == '-')) {
    end++;
  }
  if (end == start) return defVal;
  return json.substring(start, end).toInt();
}

bool extractJsonBool(const String &json, const String &key, bool defVal) {
  String searchKey = "\"" + key + "\":";
  int idx = json.indexOf(searchKey);
  if (idx == -1) return defVal;
  int start = idx + searchKey.length();
  while (start < (int)json.length() && json[start] == ' ') start++;
  if (json.startsWith("true", start)) return true;
  if (json.startsWith("false", start)) return false;
  return defVal;
}

// ==================================================
// MOTOR CONTROL L298N
// ==================================================
void motorA(int speedValue, bool forward) {
  digitalWrite(IN1, forward ? HIGH : LOW);
  digitalWrite(IN2, forward ? LOW : HIGH);
  PWM_WRITE(ENA, CH_A, constrain(speedValue, 0, 255));
}

void motorB(int speedValue, bool forward) {
  digitalWrite(IN3, forward ? HIGH : LOW);
  digitalWrite(IN4, forward ? LOW : HIGH);
  PWM_WRITE(ENB, CH_B, constrain(speedValue, 0, 255));
}

void stopMotor() {
  currentDirection = "STOP";
  pwmMotor(0, 0);
  digitalWrite(IN1, LOW);
  digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW);
  digitalWrite(IN4, LOW);
  robotMoving = false;
}

void moveRobot(String direction, int speedValue) {
  direction.toUpperCase();
  if (direction == "F" || direction == "MAJU") direction = "ATAS";
  else if (direction == "B" || direction == "MUNDUR") direction = "BAWAH";
  else if (direction == "L") direction = "KIRI";
  else if (direction == "R") direction = "KANAN";
  else if (direction == "S") direction = "STOP";

  currentDirection = direction;
  speedValue = constrain(speedValue, 0, 255);
  motorSpeed = speedValue;

  if (direction == "ATAS") {
    motorA(speedValue, true);
    motorB(speedValue, true);
    robotMoving = true;
    lastMoveMillis = millis();
  } else if (direction == "BAWAH") {
    motorA(speedValue, false);
    motorB(speedValue, false);
    robotMoving = true;
    lastMoveMillis = millis();
  } else if (direction == "KIRI") {
    motorA(speedValue, false);
    motorB(speedValue, true);
    robotMoving = true;
    lastMoveMillis = millis();
  } else if (direction == "KANAN") {
    motorA(speedValue, true);
    motorB(speedValue, false);
    robotMoving = true;
    lastMoveMillis = millis();
  } else {
    stopMotor();
  }
}

// ==================================================
// SERVO CONTROL
// ==================================================
void setLengan(int a) {
  int clamped = constrain(a, LENGAN_MIN, LENGAN_MAX);
  if (clamped != angLengan) {
    angLengan = clamped;
    servoLengan.write(angLengan);
    lastServoCmdMs = millis();
  }
}

void setCapit(int a) {
  int clamped = constrain(a, CAPIT_MIN, CAPIT_MAX);
  if (clamped != angCapit) {
    angCapit = clamped;
    servoCapit.write(angCapit);
    lastServoCmdMs = millis();
  }
}

bool servoBergerak() {
  return millis() - lastServoCmdMs < 300;
}

// ==================================================
// FORMAT TANGGAL & WAKTU RTC DS3231 + SINKRON NTP
// ==================================================
void syncRtcFromNtp() {
  if (ntpSynced || !rtcReady || WiFi.status() != WL_CONNECTED) return;
  configTime(7 * 3600, 0, "pool.ntp.org", "time.google.com");
  struct tm timeinfo;
  if (getLocalTime(&timeinfo, 1500)) {
    rtc.adjust(DateTime(timeinfo.tm_year + 1900, timeinfo.tm_mon + 1, timeinfo.tm_mday,
                        timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec));
    ntpSynced = true;
    Serial.println("RTC DS3231 berhasil disinkronkan dengan waktu internet (WIB).");
  }
}

String getDateString() {
  if (!rtcReady) return "RTC_ERROR";
  DateTime now = rtc.now();
  if (now.year() < 2020) return "RTC_ERROR";
  char buffer[15];
  snprintf(buffer, sizeof(buffer), "%02d/%02d/%04d", now.day(), now.month(), now.year());
  return String(buffer);
}

String getTimeString() {
  if (!rtcReady) return "RTC_ERROR";
  DateTime now = rtc.now();
  if (now.year() < 2020) return "RTC_ERROR";
  char buffer[10];
  snprintf(buffer, sizeof(buffer), "%02d:%02d:%02d", now.hour(), now.minute(), now.second());
  return String(buffer);
}

// ==================================================
// FIREBASE WORKER (CORE 0: HYBRID 2 SERVER)
// ==================================================
void kirimHotspot(bool nilai) {
  hotspotAda = nilai;
  fbMinta = nilai ? 1 : 0;
  Serial.printf("Firebase Hybrid: antre kirim hotspot=%s ke Server Dosen & Pribadi\n", nilai ? "true" : "false");
}

// Kirim PATCH ke satu URL Firebase
bool patchSingleUrl(WiFiClientSecure &client, HTTPClient &http, const String &url, const String &payload, int *outKode = nullptr) {
  if (!http.begin(client, url)) {
    if (outKode) *outKode = 0;
    return false;
  }
  http.addHeader("Content-Type", "application/json");
  int kode = http.PATCH(payload);
  if (outKode) *outKode = kode;
  bool ok = (kode >= 200 && kode < 300);
  if (kode > 0) {
    Serial.printf("PATCH [%s] -> HTTP %d | %s\n", url.c_str(), kode, http.getString().c_str());
  } else {
    Serial.printf("PATCH gagal [%s] (%d): %s\n", url.c_str(), kode, http.errorToString(kode).c_str());
  }
  http.end();
  return ok;
}

// Kirim status hotspot ke SERVER DOSEN & SERVER PRIBADI sekaligus
bool kirimHotspotDualServer(WiFiClientSecure &client, HTTPClient &http, bool nilai) {
  String data = nilai ? "{\"hotspot\":true}" : "{\"hotspot\":false}";

  // 1. Kirim ke Server Firebase Pribadi (agar status di HUD Netlify sinkron)
  String urlPribadi = String(FIREBASE_PRIBADI_URL) + ".json";
  patchSingleUrl(client, http, urlPribadi, data);

  // 2. Kirim ke Server Firebase Dosen (wajib berhasil)
  int kodeDosen = 0;
  bool okDosen = patchSingleUrl(client, http, String(FIREBASE_DOSEN_URL), data, &kodeDosen);
  fbKodeDosen = kodeDosen;

  return okDosen;
}

void kirimTelemetryFirebase(WiFiClientSecure &client, HTTPClient &http) {
  String url = String(FIREBASE_PRIBADI_URL) + "/telemetry.json";
  if (!http.begin(client, url)) return;
  http.addHeader("Content-Type", "application/json");

  String json = "{";
  json += "\"date\":\"" + getDateString() + "\",";
  json += "\"time\":\"" + getTimeString() + "\",";
  json += "\"amb\":" + (isnan(lastAmb) ? String("null") : String(lastAmb, 2)) + ",";
  json += "\"obj\":" + (isnan(lastObj) ? String("null") : String(lastObj, 2)) + ",";
  json += "\"sd\":" + String((sdReady && !sdTulisGagal) ? "true" : "false") + ",";
  json += "\"file\":\"/data_robot.csv\",";
  json += "\"rows\":" + String(logRows);
  json += "}";

  http.PATCH(json);
  http.end();
}

void bacaControlFirebase(WiFiClientSecure &client, HTTPClient &http) {
  String url = String(FIREBASE_PRIBADI_URL) + "/control.json";
  if (!http.begin(client, url)) return;

  int kode = http.GET();
  if (kode == 200) {
    String payload = http.getString();
    if (payload != "null" && payload.length() > 2 && payload != lastFbPayload) {
      lastFbPayload = payload;

      String dir     = extractJsonString(payload, "dir", "S");
      int pwm        = extractJsonInt(payload, "pwm", motorSpeed);
      int arm        = extractJsonInt(payload, "arm", angLengan);
      int grip       = extractJsonInt(payload, "grip", angCapit);
      bool wifiReset = extractJsonBool(payload, "wifi_reset", false);

      portENTER_CRITICAL(&cmdMux);
      fbDirCmd       = dir;
      fbPwmCmd       = pwm;
      fbArmCmd       = arm;
      fbGripCmd      = grip;
      fbWifiResetReq = wifiReset;
      fbCmdBaru      = true;
      portEXIT_CRITICAL(&cmdMux);

      Serial.printf("Firebase CMD -> dir:%s | pwm:%d | arm:%d | grip:%d\n",
                    dir.c_str(), pwm, arm, grip);
    }
  }
  http.end();
}

void resetControlAwalFirebase(WiFiClientSecure &client, HTTPClient &http) {
  String url = String(FIREBASE_PRIBADI_URL) + "/control.json";
  if (http.begin(client, url)) {
    http.addHeader("Content-Type", "application/json");
    http.PATCH("{\"dir\":\"S\",\"wifi_reset\":false}");
    http.end();
  }
}

void taskFirebase(void* param) {
  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient http;
  http.setReuse(true);
  http.setTimeout(3000);

  unsigned long lastPoll = 0;
  unsigned long lastTele = 0;
  bool initialResetDone = false;

  for (;;) {
    if (WiFi.status() == WL_CONNECTED) {
      if (!initialResetDone) {
        resetControlAwalFirebase(client, http);
        initialResetDone = true;
      }

      if (fbWifiResetReq) {
        resetControlAwalFirebase(client, http);
        vTaskDelay(300 / portTICK_PERIOD_MS);
        wm.resetSettings();
        ESP.restart();
      }

      // Prioritas 1: Kirim status hotspot ke Server Dosen & Pribadi
      int minta = fbMinta;
      if (minta != -1) {
        bool nilai = (minta == 1);
        bool ok = false;
        for (int i = 1; i <= FB_MAX_COBA && !ok; i++) {
          ok = kirimHotspotDualServer(client, http, nilai);
          if (!ok) vTaskDelay(FB_JEDA_ULANG / portTICK_PERIOD_MS);
          if (fbMinta != minta) break;
        }
        fbStatus = ok ? 1 : -1;
        if (fbMinta == minta) fbMinta = -1;
      }

      // Prioritas 2: Baca perintah kontrol dari Firebase Pribadi (Netlify)
      if (millis() - lastPoll >= FB_POLL_MS) {
        lastPoll = millis();
        bacaControlFirebase(client, http);
      }

      // Prioritas 3: Kirim data telemetri sensor ke Firebase Pribadi (Netlify)
      if (millis() - lastTele >= FB_TELEMETRY_MS) {
        lastTele = millis();
        kirimTelemetryFirebase(client, http);
      }
    }
    vTaskDelay(30 / portTICK_PERIOD_MS);
  }
}

// ==================================================
// MICROSD DATA LOGGER (DENGAN AUTO-RECOVERY)
// ==================================================
void logSensorData() {
  if (!sdReady || sdTulisGagal) {
    if (millis() - lastSdRetry > 5000) {
      lastSdRetry = millis();
      sdReady = SD.begin(SD_CS, SPI, 4000000);
      if (sdReady) sdTulisGagal = false;
    }
    if (!sdReady) return;
  }

  if (!rtcReady || !mlxReady || isnan(lastAmb) || isnan(lastObj)) return;

  File file = SD.open("/data_robot.csv", FILE_APPEND);
  if (!file) {
    sdTulisGagal = true;
    return;
  }

  if (file.size() == 0) {
    file.println("Tanggal,Waktu,Suhu_Ambient,Suhu_Object,Lengan,Capit,Hotspot");
  }

  file.print(getDateString()); file.print(",");
  file.print(getTimeString()); file.print(",");
  file.print(lastAmb, 2);      file.print(",");
  file.print(lastObj, 2);      file.print(",");
  file.print(angLengan);       file.print(",");
  file.print(angCapit);        file.print(",");
  file.println(hotspotAda ? "1" : "0");

  logRows++;
  sdTulisGagal = false;
  file.close();
}

// ==================================================
// SERIAL MONITOR COMMANDS (K, N, A<sudut>, C<sudut>, W, ?)
// ==================================================
void printStatus() {
  Serial.println("===== STATUS ROBOT (HYBRID CLOUD FIREBASE) =====");
  Serial.printf("WiFi     : %s | SSID: %s | IP: %s\n",
                WiFi.status() == WL_CONNECTED ? "OK" : "OFFLINE",
                WiFi.SSID().c_str(),
                WiFi.localIP().toString().c_str());
  Serial.printf("RTC      : %s | %s %s\n", rtcReady ? "OK" : "--", getDateString().c_str(), getTimeString().c_str());
  Serial.printf("MLX      : %s | obj %.2f C, amb %.2f C (batas %.1f C)\n", mlxReady ? "OK" : "--", lastObj, lastAmb, SUHU_HOTSPOT);
  Serial.printf("SD       : %s (%lu baris)\n", (sdReady && !sdTulisGagal) ? "OK" : "--", logRows);
  Serial.printf("Servo    : Arm %d deg | Grip %d deg\n", angLengan, angCapit);
  Serial.printf("Motor    : Arah %s | PWM %d\n", currentDirection.c_str(), motorSpeed);
  Serial.printf("Hotspot  : %s | Server Dosen %s (HTTP %d)\n",
                hotspotAda ? "true" : "false",
                fbStatus == 1 ? "OK" : (fbStatus == -1 ? "GAGAL" : "STANDBY"),
                (int)fbKodeDosen);
  Serial.println("Ketik 'W' untuk reset WiFiManager");
  Serial.println("================================================");
}

void bacaSerial() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      rxSer.trim();
      if (rxSer.length()) {
        if (rxSer == "K" || rxSer == "k") kirimHotspot(true);
        else if (rxSer == "N" || rxSer == "n") kirimHotspot(false);
        else if (rxSer == "?") printStatus();
        else if (rxSer == "W" || rxSer == "w") {
          Serial.println("Mereset pengaturan WiFiManager dan restart...");
          wm.resetSettings();
          delay(1000);
          ESP.restart();
        }
        else if ((rxSer[0] == 'A' || rxSer[0] == 'a') && rxSer.length() >= 2) setLengan(rxSer.substring(1).toInt());
        else if ((rxSer[0] == 'C' || rxSer[0] == 'c') && rxSer.length() >= 2) setCapit(rxSer.substring(1).toInt());
        rxSer = "";
      }
    } else if (rxSer.length() < 10) {
      rxSer += c;
    }
  }
}

// ==================================================
// WIFIMANAGER SETUP & AUTO-RECONNECT
// ==================================================
void setupWiFiManager() {
  WiFi.mode(WIFI_STA);
  wm.setConfigPortalTimeout(180);
  wm.setConnectTimeout(15);

  Serial.println("Memulai WiFiManager...");
  Serial.printf("Jika belum konek, sambungkan HP ke WiFi: %s (Pass: %s)\n", AP_NAME, AP_PASS);

  bool res = wm.autoConnect(AP_NAME, AP_PASS);
  if (res) {
    wifiWasOK = true;
    Serial.println("WiFi terhubung via WiFiManager!");
    Serial.print("IP ESP32: ");
    Serial.println(WiFi.localIP());
    syncRtcFromNtp();
  } else {
    Serial.println("Gagal konek WiFi / Portal Timeout. Mencoba ulang di latar belakang...");
  }
  WiFi.setSleep(false);
}

void wifiMaintain() {
  if (WiFi.status() == WL_CONNECTED) {
    if (!wifiWasOK) {
      wifiWasOK = true;
      Serial.print("WiFi tersambung kembali. IP: ");
      Serial.println(WiFi.localIP());
      syncRtcFromNtp();
    }
    return;
  }
  wifiWasOK = false;
  if (millis() - lastWifiTry < 15000) return;
  lastWifiTry = millis();
  WiFi.reconnect();
}

// ==================================================
// SETUP
// ==================================================
void setup() {
  Serial.begin(115200);
  delay(300);

  pinMode(IN1, OUTPUT);
  pinMode(IN2, OUTPUT);
  pinMode(IN3, OUTPUT);
  pinMode(IN4, OUTPUT);
  PWM_ATTACH(ENA, CH_A);
  PWM_ATTACH(ENB, CH_B);
  stopMotor();

  ESP32PWM::allocateTimer(0);
  ESP32PWM::allocateTimer(1);
  servoLengan.setPeriodHertz(50);
  servoCapit.setPeriodHertz(50);
  servoLengan.attach(SERVO_LENGAN_PIN, SERVO_MIN_US, SERVO_MAX_US);
  servoCapit.attach(SERVO_CAPIT_PIN, SERVO_MIN_US, SERVO_MAX_US);
  servoLengan.write(angLengan);
  servoCapit.write(angCapit);

  Wire.begin(21, 22);
  mlxReady = mlx.begin();
  rtcReady = rtc.begin();
  if (rtcReady && rtc.lostPower()) {
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
  }

  SPI.begin(SD_SCK, SD_MISO, SD_MOSI, SD_CS);
  sdReady = SD.begin(SD_CS, SPI, 4000000);
  if (sdReady) {
    File existingLog = SD.open("/data_robot.csv", FILE_READ);
    if (existingLog) {
      while (existingLog.available()) {
        if (existingLog.read() == '\n') logRows++;
      }
      existingLog.close();
      if (logRows > 0) logRows--;
    }
  }

  setupWiFiManager();

  xTaskCreatePinnedToCore(taskFirebase, "firebase", 8192, NULL, 1, NULL, 0);

  printStatus();
}

// ==================================================
// LOOP (CORE 1)
// ==================================================
void loop() {
  bacaSerial();
  wifiMaintain();

  if (fbCmdBaru) {
    String dir;
    int pwm, arm, grip;

    portENTER_CRITICAL(&cmdMux);
    dir       = fbDirCmd;
    pwm       = fbPwmCmd;
    arm       = fbArmCmd;
    grip      = fbGripCmd;
    fbCmdBaru = false;
    portEXIT_CRITICAL(&cmdMux);

    setLengan(arm);
    setCapit(grip);
    moveRobot(dir, pwm);
  }

  if (robotMoving && millis() - lastMoveMillis > MOVE_TIMEOUT) {
    stopMotor();
    Serial.println("FAILSAFE: motor dihentikan (timeout)");
  }

  // Baca sensor suhu setiap 1 detik & otomatis lapor ke Server Dosen jika >= 45.0 C
  if (millis() - lastSensorMillis >= SENSOR_INTERVAL) {
    lastSensorMillis = millis();
    if (mlxReady) {
      float obj = mlx.readObjectTempC();
      float amb = mlx.readAmbientTempC();
      lastObj = (obj < -40 || obj > 380) ? NAN : obj;
      lastAmb = (amb < -40 || amb > 125) ? NAN : amb;

#if AUTO_HOTSPOT
      if (!isnan(lastObj) && lastObj >= SUHU_HOTSPOT && !hotspotAda) {
        Serial.printf("HOTSPOT TERDETEKSI! Suhu objek: %.2f C (>= %.1f C)\n", lastObj, SUHU_HOTSPOT);
        kirimHotspot(true);
      }
#endif
    }
  }

  if (millis() - lastLogMillis >= LOG_INTERVAL && !servoBergerak()) {
    lastLogMillis = millis();
    logSensorData();
  }
}