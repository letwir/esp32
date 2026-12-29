// XIAO ESP32-S3 two-tier stack: Sense expansion on B2B (GPIO38-42) + Wio-SX1262
// on the D0-D10 side headers.
//   Port 9102 /metrics : strictly SenseCAP X1 LoRa RX metrics (ingest_path="esp32_lora").
//   Port 80   /metrics : host + Sense metrics; /snapshot.jpg : camera JPEG.
// LORA_PIN_LAYOUT_D0_D10 1 = Wio-SX1262 on D0-D10 (Sense B2B stays free, enabled).
// LORA_PIN_LAYOUT_D0_D10 0 = legacy SX1262 on B2B GPIO38-42 (no Sense peripherals).
#ifndef LORA_PIN_LAYOUT_D0_D10
#define LORA_PIN_LAYOUT_D0_D10 1
#endif
#if LORA_PIN_LAYOUT_D0_D10 == 1
#define ENABLE_SENSE_PERIPHERALS 1
#else
#define ENABLE_SENSE_PERIPHERALS 0
#endif

#ifndef LORA_TX_ENABLED
#define LORA_TX_ENABLED 0
#endif
#if LORA_TX_ENABLED != 0
#error "This exporter is strictly RX-only; LoRa TX must remain disabled"
#endif

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiMulti.h>
#include <WebServer.h>
#include <SPI.h>
#include <RadioLib.h>
#include <esp_timer.h>
#include <mbedtls/aes.h>
#include <time.h>
#if ENABLE_SENSE_PERIPHERALS
#include <ESP_I2S.h>
#include <esp_camera.h>
#include <math.h>
#endif
#include "meshtastic_lora_decoder.h"
#include "secrets.h" // Copy secrets.example.h locally; never commit credentials.

namespace {
#if LORA_PIN_LAYOUT_D0_D10 == 1
// Wio-SX1262 on the XIAO side headers (D macros come from the XIAO ESP32S3 core).
constexpr int LORA_DIO1 = D1, LORA_RST = D2, LORA_BUSY = D3, LORA_CS = D4;
constexpr int LORA_RF_SW = D5, LORA_SCK = D8, LORA_MISO = D9, LORA_MOSI = D10;
#else
constexpr int LORA_CS = 41, LORA_DIO1 = 39, LORA_RST = 42, LORA_BUSY = 40;
constexpr int LORA_RF_SW = 38, LORA_SCK = 7, LORA_MISO = 8, LORA_MOSI = 9;
#endif
SX1262 radio = new Module(LORA_CS, LORA_DIO1, LORA_RST, LORA_BUSY, SPI);
WiFiMulti wifiMulti;
WebServer host_server(80);
WebServer lora_server(9102);
x1::NodeStore nodes;
mbedtls_aes_context aes;
bool aes_ready = false;
volatile bool rx_pending = false; // ISR only signals; main loop owns all state.
std::uint8_t expected_channel_hash = 0;
char gateway_id[32]{};
std::size_t wifi_ap_count = 0;
std::uint32_t last_wifi_attempt = 0, last_radio_attempt = 0;

#if ENABLE_SENSE_PERIPHERALS
I2SClass mic;
bool mic_ready = false, camera_ready = false;
double mic_rms = NAN;
std::uint32_t last_mic_sample = 0;

// Pin map identical to esp32s3_sense/esp32s3_sense.ino (Sense B2B).
bool start_camera() {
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
double sample_mic_level() {
    constexpr int count = 320;
    int16_t samples[count];
    if (mic.readBytes(reinterpret_cast<char *>(samples), sizeof(samples)) != sizeof(samples))
        return NAN;
    int64_t sum = 0, squares = 0; // Remove the PDM DC offset before RMS.
    for (const int32_t sample : samples) {
        sum += sample;
        squares += static_cast<int64_t>(sample) * sample;
    }
    return sqrt(static_cast<double>(count * squares - sum * sum)) / (count * 32768.0);
}
void serve_snapshot() {
    camera_fb_t *frame = camera_ready ? esp_camera_fb_get() : nullptr;
    if (!frame) {
        host_server.send(503, "text/plain", "Camera capture unavailable\n");
        return;
    }
    host_server.sendHeader("Cache-Control", "no-store");
    host_server.setContentLength(frame->len);
    host_server.send(200, "image/jpeg", "");
    host_server.sendContent(reinterpret_cast<const char *>(frame->buf), frame->len);
    esp_camera_fb_return(frame);
}
#endif

void register_wifi_ap(const char *ssid, const char *password) {
    if (ssid != nullptr && ssid[0] != '\0') {
        wifiMulti.addAP(ssid, password != nullptr ? password : "");
        ++wifi_ap_count;
    }
}
void IRAM_ATTR received() { rx_pending = true; }
std::uint64_t uptime_seconds() {
    return static_cast<std::uint64_t>(esp_timer_get_time()) / 1000000ULL;
}
void arm_receive() {
    const int state = radio.startReceive();
    nodes.stats().radio_ready = state == RADIOLIB_ERR_NONE;
    if (state != RADIOLIB_ERR_NONE) nodes.record_error(x1::DecodeError::Radio);
}
bool initialize_radio() {
    // SX1262 DIO2 drives its RF switch; RF_SW is the board's RXEN line.
    // DIO3 supplies the 1.8V TCXO. begin configures registers, not an on-air TX.
    ConfigLoRa_t cfg{};
    // Meshtastic v2.8.4 JP LONG_FAST default slot 12:
    // 920.5 + 0.125 + (djb2("LongFast") % 12) * 0.25 = 923.375 MHz
    cfg.frequency = 923375000UL;
    cfg.bandwidth = 250000UL;
    cfg.spreadingFactor = 11;
    cfg.codingRate = 5;
    cfg.syncWord = 0x2B;
    cfg.power = 0;
    cfg.preambleLength = 16;
    const int state = radio.begin(cfg);
    if (state != RADIOLIB_ERR_NONE) {
        nodes.record_error(x1::DecodeError::Radio);
        nodes.stats().radio_ready = false;
        return false;
    }
    radio.setRfSwitchPins(LORA_RF_SW, RADIOLIB_NC);
    if (radio.setTCXO(Voltage1V8) != RADIOLIB_ERR_NONE ||
        radio.setRegulatorDCDC() != RADIOLIB_ERR_NONE ||
        radio.setDio2AsRfSwitch(true) != RADIOLIB_ERR_NONE ||
        radio.setCRC(2) != RADIOLIB_ERR_NONE) {
        nodes.record_error(x1::DecodeError::Radio);
        nodes.stats().radio_ready = false;
        return false;
    }
    radio.setDio1Action(received);
    arm_receive();
    return nodes.stats().radio_ready;
}
bool initialize_key() {
    std::uint8_t key[32]{};
    std::size_t key_len = 0;
    if (!x1::expand_psk(LORA_PSK, sizeof(LORA_PSK), key, key_len)) return false;
    // Meshtastic's channel hash is only a hint, never authentication.
    expected_channel_hash = 0;
    for (const char *p = LORA_CHANNEL_NAME; *p != '\0'; ++p)
        expected_channel_hash ^= static_cast<std::uint8_t>(*p);
    for (std::size_t i = 0; i < key_len; ++i) expected_channel_hash ^= key[i];
    const int state = mbedtls_aes_setkey_enc(&aes, key, static_cast<unsigned>(key_len * 8));
    // Volatile erase keeps the temporary key from being optimized away.
    volatile std::uint8_t *wipe = key;
    for (std::size_t i = 0; i < sizeof(key); ++i) wipe[i] = 0;
    return state == 0;
}
void process_receive() {
    rx_pending = false;
    nodes.record_rx();
    std::uint8_t packet[x1::MAX_LORA_PACKET]{};
    const std::size_t len = radio.getPacketLength();
    if (len < x1::LORA_HEADER_SIZE || len > sizeof(packet)) {
        nodes.record_error(x1::DecodeError::Header);
        arm_receive();
        return;
    }
    const int state = radio.readData(packet, len);
    const double rssi = radio.getRSSI(), snr = radio.getSNR();
    // Copy everything before rearming: all decoding runs outside the ISR.
    if (state != RADIOLIB_ERR_NONE) {
        nodes.record_error(x1::DecodeError::Radio);
        arm_receive();
        return;
    }
    arm_receive();
    x1::LoRaHeader header;
    if (!x1::parse_lora_header(packet, len, header)) {
        nodes.record_error(x1::DecodeError::Header);
        return;
    }
    if (header.channel_hash != expected_channel_hash) {
        nodes.record_error(x1::DecodeError::Channel);
        return;
    }
    std::uint8_t nonce[16]{}, stream_block[16]{}, plaintext[x1::MAX_DATA_SIZE]{};
    x1::build_meshtastic_nonce(header.packet_id, header.from, nonce);
    std::size_t nc_off = 0;
    // AES-CTR does not authenticate the ciphertext, sender or decoded values.
    if (!aes_ready || mbedtls_aes_crypt_ctr(&aes, len - x1::LORA_HEADER_SIZE,
            &nc_off, nonce, stream_block, packet + x1::LORA_HEADER_SIZE, plaintext) != 0) {
        nodes.record_error(x1::DecodeError::Decrypt);
        return;
    }
    x1::DecodedData decoded;
    const auto error = x1::decode_meshtastic_data(plaintext, len - x1::LORA_HEADER_SIZE, decoded);
    if (error != x1::DecodeError::None) {
        nodes.record_error(error);
        return;
    }
    const time_t now = time(nullptr);
    // Timestamp is the local RX wall clock, not the untrusted telemetry time.
    // Until SNTP synchronization, explicitly export 0 rather than fake epoch time.
    const std::uint64_t seen = now >= 1700000000 ? static_cast<std::uint64_t>(now) : 0;
    nodes.observe(header, decoded, rssi, snr, seen);
}
bool http_sink(const char *text, std::size_t len, void *context) {
    auto &server = *static_cast<WebServer *>(context);
    if (!server.client().connected()) return false;
    server.sendContent(text, len);
    return server.client().connected();
}
// Port 9102: SenseCAP X1 LoRa RX metrics ONLY. No host or Sense series here.
void serve_lora_metrics() {
    x1::FormatOptions options;
    options.gateway_id = gateway_id;
    options.export_position = EXPORT_POSITION;
    options.uptime_seconds = uptime_seconds();
    lora_server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    lora_server.sendHeader("Cache-Control", "no-store");
    lora_server.send(200, "text/plain; version=0.0.4; charset=utf-8", "");
    if (!x1::format_x1_metrics(nodes, options, http_sink, &lora_server)) {
        // Never finish a failed scrape as if it were a complete response.
        lora_server.client().stop();
        return;
    }
    lora_server.sendContent("");
}
// Port 80: host metrics plus (two-tier layout) Sense microphone/camera/radio readiness.
void serve_host_metrics() {
    char buffer[1024];
    const int n = snprintf(buffer, sizeof(buffer),
        "# TYPE esp32s3_uptime_seconds gauge\n"
        "esp32s3_uptime_seconds{gateway_id=\"%s\"} %llu\n"
        "# TYPE esp32s3_heap_free_bytes gauge\n"
        "esp32s3_heap_free_bytes{gateway_id=\"%s\"} %lu\n"
        "# TYPE esp32s3_heap_min_free_bytes gauge\n"
        "esp32s3_heap_min_free_bytes{gateway_id=\"%s\"} %lu\n"
        "# TYPE esp32s3_wifi_connected gauge\n"
        "esp32s3_wifi_connected{gateway_id=\"%s\"} %u\n"
        "# TYPE esp32s3_wifi_rssi_dbm gauge\n"
        "esp32s3_wifi_rssi_dbm{gateway_id=\"%s\"} %ld\n",
        gateway_id, static_cast<unsigned long long>(uptime_seconds()),
        gateway_id, static_cast<unsigned long>(ESP.getFreeHeap()),
        gateway_id, static_cast<unsigned long>(ESP.getMinFreeHeap()),
        gateway_id, WiFi.status() == WL_CONNECTED ? 1U : 0U,
        gateway_id, static_cast<long>(WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0));
    if (n < 0 || static_cast<std::size_t>(n) >= sizeof(buffer)) {
        host_server.send(503, "text/plain", "host metrics buffer overflow\n");
        return;
    }
#if ENABLE_SENSE_PERIPHERALS
    char sense[320], level[24] = "NaN";
    if (isfinite(mic_rms)) snprintf(level, sizeof(level), "%.6f", mic_rms);
    const int m = snprintf(sense, sizeof(sense),
        "# TYPE xiao_sense_microphone_rms_ratio gauge\n"
        "xiao_sense_microphone_rms_ratio %s\n"
        "# TYPE xiao_sense_camera_ready gauge\n"
        "xiao_sense_camera_ready %d\n"
        "# TYPE xiao_sense_lora_radio_ready gauge\n"
        "xiao_sense_lora_radio_ready %d\n",
        level, camera_ready ? 1 : 0, nodes.stats().radio_ready ? 1 : 0);
    if (m < 0 || static_cast<std::size_t>(m) >= sizeof(sense)) {
        host_server.send(503, "text/plain", "sense metrics buffer overflow\n");
        return;
    }
    host_server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    host_server.sendHeader("Cache-Control", "no-store");
    host_server.send(200, "text/plain; version=0.0.4; charset=utf-8", "");
    host_server.sendContent(buffer);
    host_server.sendContent(sense);
    host_server.sendContent("");
#else
    host_server.sendHeader("Cache-Control", "no-store");
    host_server.send(200, "text/plain; version=0.0.4; charset=utf-8", buffer);
#endif
}
} // namespace

void setup() {
    Serial.begin(115200);
    const std::uint64_t chip_id = ESP.getEfuseMac();
    snprintf(gateway_id, sizeof(gateway_id), "esp32s3-%012llx",
             static_cast<unsigned long long>(chip_id & 0xffffffffffffULL));
    mbedtls_aes_init(&aes);
    aes_ready = initialize_key();
    if (!aes_ready) {
        nodes.record_error(x1::DecodeError::Decrypt);
        Serial.println("LoRa disabled: invalid key configuration");
    }
    if (!nodes.set_allowlist(ALLOWED_NODE_IDS, ALLOWED_NODE_COUNT)) {
        Serial.println("Invalid allowlist: node ingestion is fail-closed");
    }
    pinMode(LORA_RF_SW, OUTPUT);
    digitalWrite(LORA_RF_SW, LOW);
    SPI.begin(LORA_SCK, LORA_MISO, LORA_MOSI, LORA_CS);
    if (aes_ready) initialize_radio();
#if ENABLE_SENSE_PERIPHERALS
    mic.setPinsPdmRx(42, 41);
    mic.setTimeout(100);
    mic_ready = mic.begin(I2S_MODE_PDM_RX, 16000, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO);
    camera_ready = start_camera();
#endif
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
#ifdef WIFI_SSID_1
#ifndef WIFI_PASSWORD_1
#define WIFI_PASSWORD_1 ""
#endif
    register_wifi_ap(WIFI_SSID_1, WIFI_PASSWORD_1);
#else
    register_wifi_ap(WIFI_SSID, WIFI_PASSWORD);
#endif
#ifdef WIFI_SSID_2
#ifndef WIFI_PASSWORD_2
#define WIFI_PASSWORD_2 ""
#endif
    register_wifi_ap(WIFI_SSID_2, WIFI_PASSWORD_2);
#endif
#ifdef WIFI_SSID_3
#ifndef WIFI_PASSWORD_3
#define WIFI_PASSWORD_3 ""
#endif
    register_wifi_ap(WIFI_SSID_3, WIFI_PASSWORD_3);
#endif
    if (wifi_ap_count > 0) {
        wifiMulti.run();
    }
    last_wifi_attempt = millis();
    configTime(0, 0, NTP_SERVER);
    host_server.on("/metrics", HTTP_GET, serve_host_metrics);
#if ENABLE_SENSE_PERIPHERALS
    host_server.on("/snapshot.jpg", HTTP_GET, serve_snapshot);
#endif
    lora_server.on("/metrics", HTTP_GET, serve_lora_metrics);
    host_server.begin();
    lora_server.begin();
}
void loop() {
    if (rx_pending && nodes.stats().radio_ready) process_receive();
    host_server.handleClient();
    lora_server.handleClient();
    const std::uint32_t now = millis();
#if ENABLE_SENSE_PERIPHERALS
    if (mic_ready && now - last_mic_sample >= 250U) {
        last_mic_sample = now;
        mic_rms = sample_mic_level();
    }
#endif
    if (wifi_ap_count > 0 && WiFi.status() != WL_CONNECTED && now - last_wifi_attempt >= 30000U) {
        wifiMulti.run();
        last_wifi_attempt = millis();
    }
    if (aes_ready && !nodes.stats().radio_ready && now - last_radio_attempt >= 10000U) {
        last_radio_attempt = now;
        initialize_radio();
    }
    delay(1);
}
