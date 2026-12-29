#include <Arduino.h>
#include <ESP_I2S.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_camera.h>
#include <esp_timer.h>
#include <math.h>

#if defined(SENSE_PARENT_WIFI)
#include <secrets.h>
#define SENSE_WIFI 1
#elif __has_include("secrets.h")
#include "secrets.h"
#define SENSE_WIFI 1
#else
#define SENSE_WIFI 0
#endif

static I2SClass mic;
static WebServer server(80);
static bool micReady;
static bool cameraReady;
static double rms = NAN;

static bool startCamera() {
  camera_config_t c{};
  c.pin_pwdn = -1;
  c.pin_reset = -1;
  c.pin_xclk = 10;
  c.pin_sccb_sda = 40;
  c.pin_sccb_scl = 39;
  c.pin_d0 = 15;
  c.pin_d1 = 17;
  c.pin_d2 = 18;
  c.pin_d3 = 16;
  c.pin_d4 = 14;
  c.pin_d5 = 12;
  c.pin_d6 = 11;
  c.pin_d7 = 48;
  c.pin_vsync = 38;
  c.pin_href = 47;
  c.pin_pclk = 13;
  c.xclk_freq_hz = 20000000;
  c.pixel_format = PIXFORMAT_JPEG;
  c.frame_size = FRAMESIZE_QVGA;
  c.jpeg_quality = 12;
  c.fb_count = 1;
  c.fb_location = psramFound() ? CAMERA_FB_IN_PSRAM : CAMERA_FB_IN_DRAM;
  c.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
  const esp_err_t result = esp_camera_init(&c);
  if (result != ESP_OK) Serial.printf("Camera init failed: %s\n", esp_err_to_name(result));
  return result == ESP_OK;
}

static double sampleLevel() {
  constexpr int count = 320;
  int16_t samples[count];
  if (mic.readBytes(reinterpret_cast<char *>(samples), sizeof(samples)) != sizeof(samples)) {
    return NAN;
  }

  // Remove the microphone's DC offset before estimating sound level.
  int64_t sum = 0;
  int64_t squares = 0;
  for (const int32_t sample : samples) {
    sum += sample;
    squares += static_cast<int64_t>(sample) * sample;
  }
  return sqrt(static_cast<double>(count * squares - sum * sum)) / (count * 32768.0);
}

static void metrics() {
  char body[640];
  char level[24] = "NaN";
  if (isfinite(rms)) snprintf(level, sizeof(level), "%.6f", rms);
  snprintf(body, sizeof(body),
           "# TYPE xiao_sense_uptime_seconds gauge\nxiao_sense_uptime_seconds %lld\n"
           "# TYPE xiao_sense_free_heap_bytes gauge\nxiao_sense_free_heap_bytes %u\n"
           "# TYPE xiao_sense_wifi_rssi_dbm gauge\nxiao_sense_wifi_rssi_dbm %ld\n"
           "# TYPE xiao_sense_microphone_rms_ratio gauge\nxiao_sense_microphone_rms_ratio %s\n"
           "# TYPE xiao_sense_camera_ready gauge\nxiao_sense_camera_ready %d\n",
           esp_timer_get_time() / 1000000, ESP.getFreeHeap(),
           static_cast<long>(WiFi.RSSI()), level, cameraReady);
  server.send(200, "text/plain; version=0.0.4; charset=utf-8", body);
}

static void snapshot() {
  camera_fb_t *frame = cameraReady ? esp_camera_fb_get() : nullptr;
  if (!frame) {
    server.send(503, "text/plain", "Camera capture unavailable\n");
    return;
  }
  server.sendHeader("Cache-Control", "no-store");
  server.setContentLength(frame->len);
  server.send(200, "image/jpeg", "");
  server.sendContent(reinterpret_cast<const char *>(frame->buf), frame->len);
  esp_camera_fb_return(frame);
}

void setup() {
  Serial.begin(115200);
  mic.setPinsPdmRx(42, 41);
  mic.setTimeout(100);
  micReady = mic.begin(I2S_MODE_PDM_RX, 16000, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO);
  cameraReady = startCamera();

#if SENSE_WIFI
  if (WIFI_SSID[0] != '\0') {
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    server.on("/metrics", HTTP_GET, metrics);
    server.on("/snapshot.jpg", HTTP_GET, snapshot);
  }
#endif
}

void loop() {
  static bool listening;
  if (WiFi.status() == WL_CONNECTED) {
    if (!listening) {
      server.begin();
      listening = true;
    }
    server.handleClient();
  }

  static uint32_t lastSample;
  static uint32_t lastReport;
  const uint32_t now = millis();
  if (micReady && now - lastSample >= 250) {
    lastSample = now;
    rms = sampleLevel();
  }
  if (now - lastReport >= 2000) {
    lastReport = now;
    camera_fb_t *frame = cameraReady ? esp_camera_fb_get() : nullptr;
    Serial.printf("uptime_s=%lld mic_rms=%.6f camera_jpeg_bytes=%u free_heap=%u ip=%s\n",
                  esp_timer_get_time() / 1000000, rms,
                  frame ? static_cast<unsigned>(frame->len) : 0, ESP.getFreeHeap(),
                  WiFi.localIP().toString().c_str());
    if (frame) esp_camera_fb_return(frame);
  }
  delay(2);
}
