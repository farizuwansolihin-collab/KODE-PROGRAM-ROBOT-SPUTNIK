#include "esp_camera.h"
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include "esp_http_server.h"
#include "esp_wifi.h"
#include <lwip/sockets.h>
#include <WiFiManager.h>

const char* PORTAL_SSID = "ESP32camsputnik";
const char* PORTAL_PASS = "12345678";

#define FLASH_LED_PIN 4

// Pin mapping AI Thinker ESP32-CAM
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

WebServer server(80);
httpd_handle_t stream_httpd = NULL;
SemaphoreHandle_t cameraMutex = NULL;
bool flashState = false;

static esp_err_t stream_handler(httpd_req_t *req) {
  camera_fb_t * fb = NULL;
  esp_err_t res = httpd_resp_set_type(req, "multipart/x-mixed-replace;boundary=frame");
  if (res != ESP_OK) return res;

  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store, no-cache, must-revalidate, max-age=0");
  httpd_resp_set_hdr(req, "Pragma", "no-cache");

  int sockfd = httpd_req_to_sockfd(req);
  if (sockfd >= 0) {
    int nodelay = 1;
    setsockopt(sockfd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));
    int sndbuf = 32768;
    setsockopt(sockfd, SOL_SOCKET, SO_SNDBUF, &sndbuf, sizeof(sndbuf));
  }

  char part_buf[64];
  while (true) {
    if (xSemaphoreTake(cameraMutex, pdMS_TO_TICKS(50)) != pdTRUE) {
      vTaskDelay(1);
      continue;
    }

    fb = esp_camera_fb_get();
    if (!fb) {
      xSemaphoreGive(cameraMutex);
      vTaskDelay(pdMS_TO_TICKS(5));
      continue;
    }

    if (fb->len < 4 || fb->buf[0] != 0xFF || fb->buf[1] != 0xD8 ||
        fb->buf[fb->len - 2] != 0xFF || fb->buf[fb->len - 1] != 0xD9) {
      esp_camera_fb_return(fb);
      xSemaphoreGive(cameraMutex);
      vTaskDelay(1);
      continue;
    }

    size_t hlen = snprintf(part_buf, sizeof(part_buf),
      "--frame\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n",
      (unsigned int)fb->len);

    res = httpd_resp_send_chunk(req, part_buf, hlen);
    if (res == ESP_OK) res = httpd_resp_send_chunk(req, (const char *)fb->buf, fb->len);
    if (res == ESP_OK) res = httpd_resp_send_chunk(req, "\r\n", 2);

    esp_camera_fb_return(fb);
    fb = NULL;
    xSemaphoreGive(cameraMutex);

    if (res != ESP_OK) break;
    vTaskDelay(1);
  }
  return res;
}

void startCameraServer() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.server_port = 81;
  config.ctrl_port = 32769;
  config.task_priority = tskIDLE_PRIORITY + 3;
  config.core_id = 1;
  config.max_uri_handlers = 2;
  config.max_open_sockets = 2;
  config.lru_purge_enable = true;
  config.send_wait_timeout = 2;
  config.recv_wait_timeout = 2;

  httpd_uri_t stream_uri = {
    .uri = "/stream",
    .method = HTTP_GET,
    .handler = stream_handler,
    .user_ctx = NULL
  };

  if (httpd_start(&stream_httpd, &config) == ESP_OK) {
    httpd_register_uri_handler(stream_httpd, &stream_uri);
  }
}

void handleStatus() {
  sensor_t * s = esp_camera_sensor_get();
  String activeSSID = (WiFi.getMode() == WIFI_AP) ? String(PORTAL_SSID) : WiFi.SSID();
  String activeIP = (WiFi.getMode() == WIFI_AP) ? WiFi.softAPIP().toString() : WiFi.localIP().toString();
  int clientCount = (WiFi.getMode() == WIFI_AP) ? WiFi.softAPgetStationNum() : 1;

  String json = "{";
  json += "\"framesize\":" + String(s ? s->status.framesize : 5) + ",";
  json += "\"quality\":" + String(s ? s->status.quality : 16) + ",";
  json += "\"vflip\":" + String(s ? s->status.vflip : 0) + ",";
  json += "\"hmirror\":" + String(s ? s->status.hmirror : 0) + ",";
  json += "\"flash\":" + String(flashState ? "true" : "false") + ",";
  json += "\"ssid\":\"" + activeSSID + "\",";
  json += "\"ip\":\"" + activeIP + "\",";
  json += "\"clients\":" + String(clientCount);
  json += "}";
  server.send(200, "application/json", json);
}

void handleControl() {
  if (!server.hasArg("var") || !server.hasArg("val")) {
    server.send(400, "text/plain", "Parameter tidak lengkap");
    return;
  }

  String variable = server.arg("var");
  int value = server.arg("val").toInt();
  sensor_t * s = esp_camera_sensor_get();
  if (!s) {
    server.send(500, "text/plain", "Sensor tidak tersedia");
    return;
  }

  int result = -1;
  if (xSemaphoreTake(cameraMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
    if (variable == "framesize") {
      if (value >= 0 && value <= 13) result = s->set_framesize(s, (framesize_t)value);
    } else if (variable == "quality") {
      if (value >= 10 && value <= 28) result = s->set_quality(s, value);
    } else if (variable == "vflip") {
      result = s->set_vflip(s, value ? 1 : 0);
    } else if (variable == "hmirror") {
      result = s->set_hmirror(s, value ? 1 : 0);
    }
    xSemaphoreGive(cameraMutex);
  }

  if (result == 0) server.send(200, "text/plain", "OK");
  else server.send(400, "text/plain", "Gagal menerapkan pengaturan");
}

void handleFlash() {
  flashState = (server.arg("state") == "1");
  digitalWrite(FLASH_LED_PIN, flashState ? HIGH : LOW);
  server.send(200, "text/plain", flashState ? "FLASH ON" : "FLASH OFF");
}

void handleCapture() {
  if (xSemaphoreTake(cameraMutex, pdMS_TO_TICKS(300)) != pdTRUE) {
    server.send(503, "text/plain", "Kamera sibuk");
    return;
  }

  camera_fb_t * fb = esp_camera_fb_get();
  if (fb) esp_camera_fb_return(fb);
  fb = esp_camera_fb_get();

  if (!fb) {
    xSemaphoreGive(cameraMutex);
    server.send(500, "text/plain", "Gagal mengambil gambar");
    return;
  }

  WiFiClient client = server.client();
  server.setContentLength(fb->len);
  server.send(200, "image/jpeg", "");
  client.write(fb->buf, fb->len);

  esp_camera_fb_return(fb);
  xSemaphoreGive(cameraMutex);
}

void handleResetWiFi() {
  server.send(200, "text/plain", "Pengaturan WiFi dihapus. Restart...");
  delay(1000);
  WiFiManager wm;
  wm.resetSettings();
  ESP.restart();
}

bool initCamera() {
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM;
  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;
  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;
  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;
  config.pin_pclk = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;
  config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;

  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;

  bool hasPsram = psramFound();
  config.frame_size = hasPsram ? FRAMESIZE_QVGA : FRAMESIZE_QQVGA;
  config.jpeg_quality = 16;
  config.fb_count = hasPsram ? 3 : 1;
  config.fb_location = hasPsram ? CAMERA_FB_IN_PSRAM : CAMERA_FB_IN_DRAM;
  config.grab_mode = CAMERA_GRAB_LATEST;

  if (esp_camera_init(&config) != ESP_OK) return false;

  sensor_t * s = esp_camera_sensor_get();
  if (s) {
    s->set_brightness(s, 0);
    s->set_contrast(s, 0);
    s->set_saturation(s, 0);
    s->set_whitebal(s, 1);
    s->set_awb_gain(s, 1);
    s->set_exposure_ctrl(s, 1);
    s->set_aec2(s, 0);
    s->set_gain_ctrl(s, 1);
    s->set_gainceiling(s, (gainceiling_t)2);
    s->set_lenc(s, 1);
    s->set_dcw(s, 1);
  }
  return true;
}

void setup() {
  Serial.begin(115200);
  pinMode(FLASH_LED_PIN, OUTPUT);
  digitalWrite(FLASH_LED_PIN, LOW);

  cameraMutex = xSemaphoreCreateMutex();
  if (!initCamera()) {
    while (true) delay(1000);
  }

  WiFi.mode(WIFI_STA);
  WiFiManager wm;
  wm.setConfigPortalTimeout(180);
  bool connected = wm.autoConnect(PORTAL_SSID, PORTAL_PASS);

  if (!connected) {
    WiFi.mode(WIFI_AP);
    WiFi.softAPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0));
    WiFi.softAP(PORTAL_SSID, PORTAL_PASS, 6, false, 2);
  }

  WiFi.setSleep(false);
  esp_wifi_set_ps(WIFI_PS_NONE);
  esp_wifi_set_max_tx_power(78);

  if (MDNS.begin("esp32cam")) {
    MDNS.addService("http", "tcp", 80);
  }

  Serial.println("================================");
  Serial.print("IP ESP32-CAM : ");
  Serial.println(connected ? WiFi.localIP() : WiFi.softAPIP());
  Serial.println("mDNS         : esp32cam.local");
  Serial.println("================================");

  // Wajib aktif agar file HTML di HP/Laptop bisa mengirim perintah ke ESP32-CAM
  server.enableCORS(true);

  server.on("/", HTTP_GET, []() {
    server.send(200, "text/plain", "ESP32-CAM API Aktif. Buka file index.html di HP/Laptop Anda.");
  });
  server.on("/status", HTTP_GET, handleStatus);
  server.on("/control", HTTP_GET, handleControl);
  server.on("/flash", HTTP_GET, handleFlash);
  server.on("/capture", HTTP_GET, handleCapture);
  server.on("/resetwifi", HTTP_GET, handleResetWiFi);

  server.begin();
  startCameraServer();
}

void loop() {
  server.handleClient();
  delay(2);
}