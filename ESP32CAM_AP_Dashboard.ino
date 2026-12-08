
#include "esp_camera.h"
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include "esp_http_server.h"
#include "esp_wifi.h"
#include <lwip/sockets.h>

// Konfigurasi Hotspot ESP32-CAM (Password minimal 8 karakter)
const char* AP_SSID = "ESP32camsputnik";
const char* AP_PASS = "12345678";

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
SemaphoreHandle_t cameraMutex = NULL; // Mencegah tabrakan stream vs capture
bool flashState = false;

// Dashboard utama Live Camera (Ringan + Auto-Reconnect)
static const char DASHBOARD_HTML[] PROGMEM = R"ESP32HTML(
<!DOCTYPE html>
<html lang="id">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<meta name="theme-color" content="#080d18">
<title>ESP32-CAM | Smooth Live</title>
<style>
:root{--bg:#080d18;--panel:#111a2b;--panel2:#172238;--line:#26344d;--txt:#edf3ff;--muted:#91a0b8;--green:#35d49a;--blue:#66a8ff;--red:#ff647c}
*{box-sizing:border-box}body{margin:0;background:radial-gradient(ellipse at top,#152641 0,#080d18 55%);color:var(--txt);font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;min-height:100vh}
.wrap{max-width:1100px;margin:auto;padding:18px}.top{display:flex;justify-content:space-between;align-items:center;gap:12px;margin-bottom:16px;flex-wrap:wrap}
.brand{display:flex;align-items:center;gap:12px}.logo{width:40px;height:40px;border-radius:12px;background:linear-gradient(135deg,#3bd6a0,#3985ff);display:grid;place-items:center;font-size:20px}
h1{font-size:18px;margin:0;letter-spacing:.3px}.sub{color:var(--muted);font-size:12px;margin-top:2px}
.pill{border:1px solid #23684f;background:#102a25;color:#70e6b5;border-radius:30px;padding:7px 12px;font-size:12px;white-space:nowrap}
.grid{display:grid;grid-template-columns:minmax(0,1.7fr) minmax(260px,.8fr);gap:16px}
.card{background:linear-gradient(145deg,rgba(21,32,52,.96),rgba(14,22,37,.96));border:1px solid var(--line);border-radius:16px;overflow:hidden;box-shadow:0 12px 32px #0004}
.cardhead{padding:13px 16px;border-bottom:1px solid var(--line);display:flex;justify-content:space-between;align-items:center}
.cardhead strong{font-size:14px}.live{font-size:11px;color:#ff8b9c;display:flex;align-items:center;gap:6px}.dot{width:7px;height:7px;background:#ff526f;border-radius:50%;box-shadow:0 0 8px #ff526f}
.screen{background:#03060b;position:relative;min-height:240px;display:grid;place-items:center;overflow:hidden}
#stream{display:block;width:100%;height:auto;max-height:70vh;object-fit:contain;will-change:transform}
.overlay{position:absolute;left:10px;bottom:10px;background:#000a;border:1px solid #ffffff22;padding:5px 9px;border-radius:8px;font-size:11px;color:#d8e3f7;z-index:2}
.actions{display:flex;flex-wrap:wrap;gap:8px;padding:13px}
button,select{font:inherit;border:1px solid var(--line);border-radius:10px;background:var(--panel2);color:var(--txt);padding:9px 12px;font-size:12px;cursor:pointer}
button:hover{border-color:#5484c7}button.primary{background:linear-gradient(135deg,#267bdc,#3c9cff);border:0}button.active{border-color:var(--green);color:var(--green)}
.side{padding:15px}.section{margin-bottom:18px}.section:last-child{margin-bottom:0}.section h3{font-size:11px;color:var(--muted);font-weight:600;text-transform:uppercase;letter-spacing:1px;margin:0 0 10px}
.field{display:flex;justify-content:space-between;align-items:center;gap:10px;margin:9px 0;font-size:13px}.field span{color:#c8d3e5}
select{min-width:125px;padding:8px}.range{width:100%;accent-color:#55a8ff}.hint{font-size:11px;color:var(--muted);line-height:1.45;margin-top:6px}
.stats{display:grid;grid-template-columns:1fr 1fr;gap:8px}.stat{background:#0c1423;border:1px solid var(--line);border-radius:10px;padding:10px}.stat small{color:var(--muted);font-size:10px}.stat b{display:block;font-size:13px;margin-top:4px;word-break:break-word}
.footer{color:#71819b;font-size:11px;text-align:center;margin:16px 0 4px}
.toast{position:fixed;bottom:16px;left:50%;transform:translateX(-50%);background:#1c2b42;border:1px solid #405779;padding:9px 14px;border-radius:10px;font-size:12px;opacity:0;pointer-events:none;transition:.2s;z-index:10}.toast.show{opacity:1}
@media(max-width:760px){.wrap{padding:12px}.grid{grid-template-columns:1fr}.screen{min-height:200px}.side{padding:13px}}
</style>
</head>
<body>
<div class="wrap">
 <header class="top">
  <div class="brand"><div class="logo">◉</div><div><h1>ESP32-CAM SMOOTH</h1><div class="sub">Direct AP Mode · Low-Latency MJPEG</div></div></div>
  <div class="pill" id="connection">● MENYAMBUNG...</div>
 </header>
 <main class="grid">
  <section class="card">
   <div class="cardhead"><strong>Live Camera</strong><div class="live"><i class="dot"></i> LIVE STREAM</div></div>
   <div class="screen" id="screenBox"><img id="stream" alt="Memuat kamera..."><div class="overlay" id="streamInfo">MJPEG · QVGA · 0°</div></div>
   <div class="actions">
    <button class="primary" onclick="startStream()">▶ Mulai / Refresh</button>
    <button onclick="stopStream()">Ⅱ Hentikan</button>
    <button id="rotateBtn" onclick="rotateCamera()">↻ Rotate (0°)</button>
    <button onclick="capturePhoto()">▣ Ambil Foto</button>
    <button onclick="fullscreen()">⛶ Fullscreen</button>
    <button id="flashBtn" onclick="toggleFlash()">⚡ Flash OFF</button>
   </div>
  </section>
  <aside class="card side">
   <div class="section"><h3>Pengaturan kamera</h3>
    <div class="field"><span>Resolusi</span><select id="resolution" onchange="setControl('framesize',this.value)">
      <option value="5" selected>QVGA 320×240 (Paling Lancar)</option>
      <option value="6">CIF 400×296 (Smooth HD)</option>
      <option value="8">VGA 640×480 (Standar)</option>
      <option value="9">SVGA 800×600</option>
    </select></div>
    <div class="field"><span>Kompresi (Makin besar = makin lancar)</span><b id="qualityVal">16</b></div>
    <input class="range" id="quality" type="range" min="10" max="28" value="16" oninput="qualityVal.textContent=this.value" onchange="setControl('quality',this.value)">
    <div class="field"><span>Flip Vertikal (Sensor)</span><input type="checkbox" id="vflipChk" onchange="setControl('vflip',this.checked?1:0)"></div>
    <div class="field"><span>Mirror Horizontal</span><input type="checkbox" id="hmirrorChk" onchange="setControl('hmirror',this.checked?1:0)"></div>
    <div class="hint">Gunakan <b>QVGA</b> atau <b>CIF</b> dengan kompresi <b>16–20</b> untuk FPS tertinggi tanpa delay.</div>
   </div>
   <div class="section"><h3>Status hotspot</h3>
    <div class="stats">
     <div class="stat"><small>SSID Hotspot</small><b id="wifiStat">-</b></div>
     <div class="stat"><small>IP ESP32-CAM</small><b id="ipStat">192.168.4.1</b></div>
     <div class="stat"><small>Streaming</small><b id="streamStat">OFF</b></div>
     <div class="stat"><small>Rotasi / Res</small><b id="resStat">0° · QVGA</b></div>
    </div>
   </div>
   <div class="section"><h3>Tips Koneksi HP</h3><div class="hint">Matikan sementara <b>Data Seluler</b> di HP agar video langsung mengalir mulus dari <b>http://192.168.4.1</b>.</div></div>
  </aside>
 </main>
 <div class="footer" id="footerInfo">ESP32-CAM Smooth Mode · http://192.168.4.1</div>
</div>
<div class="toast" id="toast"></div>
<script>
const host=location.hostname||'192.168.4.1';
const stream=document.getElementById('stream');
const screenBox=document.getElementById('screenBox');
let shouldStream=false,flashOn=false,rotAngle=0,currentRes='QVGA',retryTimer=null;

function toast(msg){const t=document.getElementById('toast');t.textContent=msg;t.classList.add('show');setTimeout(()=>t.classList.remove('show'),2000)}

function updateInfoBadge(){
  streamInfo.textContent=`MJPEG · ${currentRes} · ${rotAngle}°`;
  resStat.textContent=`${rotAngle}° · ${currentRes}`;
}

function rotateCamera(){
  rotAngle=(rotAngle+90)%360;
  rotateBtn.textContent=`↻ Rotate (${rotAngle}°)`;
  if(rotAngle===90||rotAngle===270){
    const boxW=screenBox.clientWidth||320;
    const boxH=screenBox.clientHeight||240;
    const scale=Math.min(boxW/boxH,boxH/boxW);
    stream.style.transform=`rotate(${rotAngle}deg) scale(${scale.toFixed(2)})`;
  }else{
    stream.style.transform=`rotate(${rotAngle}deg) scale(1)`;
  }
  updateInfoBadge();
}

function startStream(){
  clearTimeout(retryTimer);
  shouldStream=true;
  stream.src=`http://${host}:81/stream?t=${Date.now()}`;
  streamStat.textContent='ON';
}

function stopStream(){
  clearTimeout(retryTimer);
  shouldStream=false;
  stream.src='';
  streamStat.textContent='OFF';
  toast('Streaming dihentikan');
}

// Otomatis sambung ulang jika sinyal WiFi sempat terputus
stream.onerror=()=>{
  if(!shouldStream)return;
  streamStat.textContent='RECONNECT';
  clearTimeout(retryTimer);
  retryTimer=setTimeout(()=>{
    if(shouldStream)stream.src=`http://${host}:81/stream?t=${Date.now()}`;
  },1200);
};

async function setControl(variable,value){
  try{
    const r=await fetch(`/control?var=${encodeURIComponent(variable)}&val=${encodeURIComponent(value)}`);
    if(!r.ok)throw Error();
    toast('Pengaturan diterapkan');
    if(variable==='framesize'){
      const names={'5':'QVGA','6':'CIF','8':'VGA','9':'SVGA'};
      currentRes=names[value]||'Custom';
      updateInfoBadge();
    }
  }catch(e){toast('Gagal mengubah pengaturan')}
}

async function toggleFlash(){
  flashOn=!flashOn;
  try{
    await fetch(`/flash?state=${flashOn?1:0}`);
    flashBtn.textContent=flashOn?'⚡ Flash ON':'⚡ Flash OFF';
    flashBtn.classList.toggle('active',flashOn);
  }catch(e){toast('Gagal mengatur flash')}
}

async function capturePhoto(){
  toast('Mengambil foto...');
  try{
    const r=await fetch('/capture');
    if(!r.ok)throw Error();
    const blob=await r.blob();
    const a=document.createElement('a');
    a.href=URL.createObjectURL(blob);
    a.download='esp32cam-'+Date.now()+'.jpg';
    a.click();
    URL.revokeObjectURL(a.href);
    toast('Foto tersimpan');
  }catch(e){toast('Gagal mengambil foto')}
}

function fullscreen(){if(screenBox.requestFullscreen)screenBox.requestFullscreen()}

async function checkStatus(){
  try{
    const r=await fetch('/status');
    const d=await r.json();
    connection.textContent=`● HOTSPOT AKTIF (${d.clients||1} HP)`;
    wifiStat.textContent=d.ssid||'ESP32-CAM_HOTSPOT';
    ipStat.textContent=d.ip||host;
    if(d.framesize!==undefined){
      const names={'5':'QVGA','6':'CIF','8':'VGA','9':'SVGA'};
      currentRes=names[d.framesize]||'Aktif';
      resolution.value=String(d.framesize);
      updateInfoBadge();
    }
    if(d.quality!==undefined){quality.value=d.quality;qualityVal.textContent=d.quality}
    if(d.vflip!==undefined)vflipChk.checked=!!d.vflip;
    if(d.hmirror!==undefined)hmirrorChk.checked=!!d.hmirror;
  }catch(e){connection.textContent='● MENCOBA KONEKSI'}
}

checkStatus();
startStream();
// Interval status diperpanjang ke 15 detik agar tidak mengganggu bandwidth video
setInterval(checkStatus,15000);
</script>
</body>
</html>
)ESP32HTML";

static esp_err_t stream_handler(httpd_req_t *req) {
  camera_fb_t * fb = NULL;
  esp_err_t res = httpd_resp_set_type(req, "multipart/x-mixed-replace;boundary=frame");
  if (res != ESP_OK) return res;

  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store, no-cache, must-revalidate, max-age=0");
  httpd_resp_set_hdr(req, "Pragma", "no-cache");

  // Optimasi socket TCP untuk latensi rendah dan throughput cepat
  int sockfd = httpd_req_to_sockfd(req);
  if (sockfd >= 0) {
    int nodelay = 1;
    setsockopt(sockfd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));
    int sndbuf = 32768; // Perbesar buffer kirim TCP ke 32KB
    setsockopt(sockfd, SOL_SOCKET, SO_SNDBUF, &sndbuf, sizeof(sndbuf));
  }

  char part_buf[64];
  while (true) {
    // Ambil kunci kamera secara aman (tunggu maksimal 50ms jika sedang dipakai capture)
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

    // Validasi keutuhan header & footer JPEG (Anti-Blink)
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

    // Beri jeda 1 tick (1ms) agar task WiFi LWIP bisa langsung mengirim paket ke udara
    vTaskDelay(1);
  }
  return res;
}

void startCameraServer() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.server_port = 81;
  config.ctrl_port = 32769;
  // Prioritas disetel seimbang dengan WiFi stack agar tidak memblokir pengiriman paket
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
    Serial.println("MJPEG stream server aktif pada port 81 (Smooth Mode)");
  } else {
    Serial.println("Gagal memulai stream server");
  }
}

void handleRoot() {
  server.send_P(200, "text/html", DASHBOARD_HTML);
}

void handleStatus() {
  sensor_t * s = esp_camera_sensor_get();
  String json = "{";
  json += "\"framesize\":" + String(s ? s->status.framesize : 5) + ",";
  json += "\"quality\":" + String(s ? s->status.quality : 16) + ",";
  json += "\"vflip\":" + String(s ? s->status.vflip : 0) + ",";
  json += "\"hmirror\":" + String(s ? s->status.hmirror : 0) + ",";
  json += "\"flash\":" + String(flashState ? "true" : "false") + ",";
  json += "\"ssid\":\"" + String(AP_SSID) + "\",";
  json += "\"ip\":\"" + WiFi.softAPIP().toString() + "\",";
  json += "\"clients\":" + String(WiFi.softAPgetStationNum());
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
  // Minta izin akses kamera agar tidak tabrakan dengan stream
  if (xSemaphoreTake(cameraMutex, pdMS_TO_TICKS(300)) != pdTRUE) {
    server.send(503, "text/plain", "Kamera sibuk");
    return;
  }

  // Buang 1 frame lama agar foto yang diambil benar-benar terbaru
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

  // 20MHz adalah titik paling stabil antara kecepatan FPS dan integritas sinyal OV2640
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;

  bool hasPsram = psramFound();
  config.frame_size = hasPsram ? FRAMESIZE_QVGA : FRAMESIZE_QQVGA;
  // Nilai 16 memangkas ukuran file JPEG ~30% dibanding 14 tanpa penurunan visual berarti
  config.jpeg_quality = 16;

  // Triple buffering di PSRAM agar DMA selalu punya ruang kosong untuk frame baru
  config.fb_count = hasPsram ? 3 : 1;
  config.fb_location = hasPsram ? CAMERA_FB_IN_PSRAM : CAMERA_FB_IN_DRAM;
  config.grab_mode = CAMERA_GRAB_LATEST;

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init gagal: 0x%x\n", err);
    return false;
  }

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

  Serial.printf("PSRAM: %s (Triple Buffer: %d)\n", hasPsram ? "tersedia" : "tidak tersedia", config.fb_count);
  return true;
}

void setup() {
  Serial.begin(115200);
  Serial.println();
  pinMode(FLASH_LED_PIN, OUTPUT);
  digitalWrite(FLASH_LED_PIN, LOW);

  cameraMutex = xSemaphoreCreateMutex();

  if (!initCamera()) {
    Serial.println("Periksa board, kabel kamera, dan pin mapping.");
    while (true) delay(1000);
  }

  // Konfigurasi Hotspot (Access Point) Performa Tinggi
  WiFi.disconnect(true);
  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0));
  // Channel 1 atau 6, max connection 2 agar bandwidth tidak terbagi
  bool apStarted = WiFi.softAP(AP_SSID, AP_PASS, 6, false, 2);

  // Paksa mode 802.11n (HT20) untuk throughput WiFi maksimal & nonaktifkan hemat daya
  esp_wifi_set_protocol(WIFI_IF_AP, WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N);
  esp_wifi_set_bandwidth(WIFI_IF_AP, WIFI_BW_HT20);
  WiFi.setSleep(false);
  esp_wifi_set_ps(WIFI_PS_NONE);
  esp_wifi_set_max_tx_power(78);

  if (MDNS.begin("esp32cam")) {
    Serial.println("mDNS aktif: http://esp32cam.local");
  }

  Serial.println("================================");
  Serial.println(apStarted ? "HOTSPOT ESP32-CAM AKTIF (SMOOTH)" : "GAGAL MEMBUAT HOTSPOT");
  Serial.print("Nama WiFi (SSID) : "); Serial.println(AP_SSID);
  Serial.print("Password WiFi    : "); Serial.println(AP_PASS);
  Serial.print("Alamat Dashboard : http://"); Serial.println(WiFi.softAPIP());
  Serial.println("================================");

  server.on("/", HTTP_GET, handleRoot);
  server.on("/status", HTTP_GET, handleStatus);
  server.on("/control", HTTP_GET, handleControl);
  server.on("/flash", HTTP_GET, handleFlash);
  server.on("/capture", HTTP_GET, handleCapture);

  server.onNotFound([]() {
    server.send(404, "text/plain", "Not Found");
  });

  server.begin();
  startCameraServer();
}

void loop() {
  server.handleClient();
  delay(2);
}