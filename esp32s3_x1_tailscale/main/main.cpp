// XIAO ESP32-S3 Sense + Wio-SX1262 (RX-only) over a MicroLink Tailscale tunnel.
//   Port 9102 /metrics : strictly SenseCAP X1 LoRa RX metrics (ingest_path="esp32_lora")
//   Port 80   /metrics : host + Sense metrics;  /snapshot.jpg : OV2640 JPEG
// With ALLOW_LAN_HTTP == 0 both servers answer only on the Tailnet address.
#if __has_include("secrets.h")
#include "secrets.h"
#else
#include "secrets.example.h"
#endif

#ifndef ALLOW_LAN_HTTP
#define ALLOW_LAN_HTTP 0
#endif
#ifndef EXPORT_POSITION
#define EXPORT_POSITION 0
#endif

#include <arpa/inet.h>
#include <sys/socket.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <new>

#include "driver/i2s_pdm.h"
#include "esp_camera.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_sntp.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "mbedtls/aes.h"
#include "nvs_flash.h"

extern "C" {
#include "microlink.h"
}

#include "meshtastic_lora_decoder.h"
#include "sx1262_rx.h"

namespace {
const char *TAG = "x1ts";

constexpr std::uint32_t WIFI_ATTEMPT_MS = 20000;
constexpr int BIT_GOT_IP = BIT0;
constexpr int BIT_LOST = BIT1;

// ---------------------------------------------------------------- state
EventGroupHandle_t g_wifi_events = nullptr;
microlink_t *g_ml = nullptr;
bool g_ml_started = false;
volatile bool g_sntp_started = false;
char g_gateway_id[32]{};
volatile bool g_camera_ready = false;
volatile bool g_mic_ready = false;
volatile double g_mic_rms = NAN;
TaskHandle_t g_wifi_task = nullptr;
TaskHandle_t g_mic_task = nullptr;
TaskHandle_t g_lora_task = nullptr;

x1::NodeStore g_store;
SemaphoreHandle_t g_store_mutex = nullptr;
mbedtls_aes_context g_aes;
bool g_aes_ready = false;
std::uint8_t g_expected_hash = 0;

struct WifiSlot { const char *ssid; const char *pass; };
WifiSlot g_slots[3];
int g_slot_count = 0;

std::uint64_t uptime_seconds() { return static_cast<std::uint64_t>(esp_timer_get_time()) / 1000000ULL; }

// ---------------------------------------------------------------- Tailnet gate
// Returns true when the request arrived on our Tailscale IPv4 (handles ::ffff:a.b.c.d).
bool tailnet_only_allowed(httpd_req_t *req) {
#if ALLOW_LAN_HTTP != 0
    (void)req;
    return true;
#else
    if (g_ml == nullptr || !microlink_is_connected(g_ml)) return false;
    const std::uint32_t vpn = microlink_get_vpn_ip(g_ml);  // host byte order
    if (vpn == 0) return false;
    const int fd = httpd_req_to_sockfd(req);
    if (fd < 0) return false;
    sockaddr_storage ss{};
    socklen_t len = sizeof(ss);
    if (getsockname(fd, reinterpret_cast<sockaddr *>(&ss), &len) != 0) return false;
    std::uint32_t local = 0;
    if (ss.ss_family == AF_INET) {
        local = ntohl(reinterpret_cast<sockaddr_in *>(&ss)->sin_addr.s_addr);
    } else if (ss.ss_family == AF_INET6) {
        const in6_addr &a = reinterpret_cast<sockaddr_in6 *>(&ss)->sin6_addr;
        static const std::uint8_t prefix[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF};
        if (std::memcmp(a.s6_addr, prefix, sizeof(prefix)) != 0) return false;  // not IPv4-mapped
        std::uint32_t be;
        std::memcpy(&be, a.s6_addr + 12, 4);
        local = ntohl(be);
    } else {
        return false;
    }
    return local == vpn;
#endif
}

esp_err_t send_forbidden(httpd_req_t *req) {
    httpd_resp_set_status(req, "403 Forbidden");
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_sendstr(req, "403 Forbidden: Tailnet access only\n");
}

// ---------------------------------------------------------------- Wi-Fi
void wifi_event_handler(void *, esp_event_base_t base, std::int32_t id, void *data) {
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        xEventGroupClearBits(g_wifi_events, BIT_GOT_IP);
        xEventGroupSetBits(g_wifi_events, BIT_LOST);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const auto *ev = static_cast<const ip_event_got_ip_t *>(data);
        if (ev != nullptr) {
            ESP_LOGI(TAG, "Wi-Fi LAN IP: " IPSTR, IP2STR(&ev->ip_info.ip));
        }
        xEventGroupClearBits(g_wifi_events, BIT_LOST);
        xEventGroupSetBits(g_wifi_events, BIT_GOT_IP);
    }
}

void add_slot(const char *ssid, const char *pass) {
    if (ssid != nullptr && ssid[0] != '\0' && g_slot_count < 3) {
        g_slots[g_slot_count++] = {ssid, pass != nullptr ? pass : ""};
    }
}

void start_microlink_once() {
    if (g_ml_started) return;
    microlink_config_t cfg{};
    cfg.device_name = TAILSCALE_HOSTNAME;
    if (TAILSCALE_AUTH_KEY[0] != '\0') cfg.auth_key = TAILSCALE_AUTH_KEY;  // never logged
    if (TAILSCALE_PRIORITY_PEER_IP[0] != '\0') {
        const std::uint32_t peer = microlink_parse_ip(TAILSCALE_PRIORITY_PEER_IP);
        if (peer != 0) cfg.priority_peer_ip = peer;
        else ESP_LOGW(TAG, "TAILSCALE_PRIORITY_PEER_IP is not a valid IPv4 address");
    }
    g_ml = microlink_init(&cfg);
    if (g_ml == nullptr) {
        ESP_LOGE(TAG, "microlink_init failed");
        return;
    }
    if (microlink_start(g_ml) != ESP_OK) {
        ESP_LOGE(TAG, "microlink_start failed");
        return;
    }
    g_ml_started = true;
    ESP_LOGI(TAG, "MicroLink started as '%s'", TAILSCALE_HOSTNAME);
}

void start_sntp_once() {
    if (g_sntp_started) return;
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, NTP_SERVER);
    esp_sntp_init();
    g_sntp_started = true;
}

void wifi_task(void *) {
    int slot = 0;
    bool had_ip = false;
    bool vpn_was_connected = false;
    for (;;) {
        if (g_slot_count == 0) {
            ESP_LOGW(TAG, "No Wi-Fi SSID configured (see main/secrets.example.h)");
            vTaskDelay(pdMS_TO_TICKS(30000));
            continue;
        }
        const WifiSlot &s = g_slots[slot];
        wifi_config_t wc{};
        std::strncpy(reinterpret_cast<char *>(wc.sta.ssid), s.ssid, sizeof(wc.sta.ssid) - 1);
        std::strncpy(reinterpret_cast<char *>(wc.sta.password), s.pass, sizeof(wc.sta.password) - 1);
        wc.sta.threshold.authmode = s.pass[0] != '\0' ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
        wc.sta.pmf_cfg.capable = true;
        wc.sta.pmf_cfg.required = false;
        wc.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
        ESP_LOGI(TAG, "Wi-Fi: trying slot %d (SSID '%s')", slot + 1, s.ssid);  // password never logged
        esp_wifi_disconnect();
        xEventGroupClearBits(g_wifi_events, BIT_GOT_IP | BIT_LOST);
        esp_wifi_set_config(WIFI_IF_STA, &wc);
        esp_wifi_connect();
        const EventBits_t bits = xEventGroupWaitBits(g_wifi_events, BIT_GOT_IP, pdFALSE, pdFALSE,
                                                     pdMS_TO_TICKS(WIFI_ATTEMPT_MS));
        if ((bits & BIT_GOT_IP) == 0) {
            slot = (slot + 1) % g_slot_count;  // round-robin to the next non-empty slot
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        ESP_LOGI(TAG, "Wi-Fi connected on slot %d", slot + 1);
        start_sntp_once();
        if (!had_ip) {
            start_microlink_once();
        } else if (g_ml != nullptr) {
            microlink_rebind(g_ml);  // new uplink: rebind sockets/endpoints
            ESP_LOGI(TAG, "MicroLink rebound after Wi-Fi reconnect");
        }
        had_ip = true;
        bool login_printed = false;
        // Stay on this AP until it drops; meanwhile surface interactive login if needed.
        for (;;) {
            const EventBits_t lost = xEventGroupWaitBits(g_wifi_events, BIT_LOST, pdFALSE, pdFALSE,
                                                         pdMS_TO_TICKS(2000));
            if (lost & BIT_LOST) break;
            const bool ml_connected = g_ml != nullptr && microlink_is_connected(g_ml);
            if (ml_connected && !vpn_was_connected) {
                char ip_str[16]{};
                microlink_ip_to_str(microlink_get_vpn_ip(g_ml), ip_str);
                ESP_LOGI(TAG, "Tailscale VPN connected, IP: %s", ip_str);
            }
            vpn_was_connected = ml_connected;
            if (TAILSCALE_AUTH_KEY[0] == '\0' && g_ml != nullptr && !login_printed &&
                !ml_connected) {
                char url[MICROLINK_AUTH_URL_MAX];
                if (microlink_get_auth_url(g_ml, url, sizeof(url)) == ESP_OK && url[0] != '\0') {
                    ESP_LOGI(TAG, "Tailscale login required, open: %s", url);
                    login_printed = true;
                }
            }
        }
        ESP_LOGW(TAG, "Wi-Fi lost; moving to next slot");
        slot = (slot + 1) % g_slot_count;
    }
}

bool wifi_start() {
    g_wifi_events = xEventGroupCreate();
    if (g_wifi_events == nullptr) return false;
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event_handler, nullptr));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    add_slot(WIFI_SSID_1, WIFI_PASSWORD_1);
    add_slot(WIFI_SSID_2, WIFI_PASSWORD_2);
    add_slot(WIFI_SSID_3, WIFI_PASSWORD_3);
    if (xTaskCreate(wifi_task, "wifi_rr", 6144, nullptr, 5, &g_wifi_task) != pdPASS) {
        g_wifi_task = nullptr;
        return false;
    }
    return true;
}

// ---------------------------------------------------------------- Sense: camera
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
    c.ledc_timer = LEDC_TIMER_0;
    c.ledc_channel = LEDC_CHANNEL_0;
    c.pixel_format = PIXFORMAT_JPEG;
    c.frame_size = FRAMESIZE_QVGA;
    c.jpeg_quality = 12;
    c.fb_count = 1;
    c.fb_location = CAMERA_FB_IN_PSRAM;
    c.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
    const esp_err_t r = esp_camera_init(&c);
    if (r != ESP_OK) ESP_LOGE(TAG, "Camera init failed: %s", esp_err_to_name(r));
    return r == ESP_OK;
}

// ---------------------------------------------------------------- Sense: PDM mic
void mic_task(void *) {
    i2s_chan_handle_t rx = nullptr;
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    if (i2s_new_channel(&cc, nullptr, &rx) != ESP_OK) {
        ESP_LOGE(TAG, "I2S channel alloc failed");
        vTaskDelete(nullptr);
        return;
    }
    i2s_pdm_rx_config_t pc{};
    pc.clk_cfg = I2S_PDM_RX_CLK_DEFAULT_CONFIG(16000);
    pc.slot_cfg = I2S_PDM_RX_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO);
    pc.gpio_cfg.clk = GPIO_NUM_42;
    pc.gpio_cfg.din = GPIO_NUM_41;
    if (i2s_channel_init_pdm_rx_mode(rx, &pc) != ESP_OK || i2s_channel_enable(rx) != ESP_OK) {
        ESP_LOGE(TAG, "PDM mic init failed");
        i2s_del_channel(rx);
        vTaskDelete(nullptr);
        return;
    }
    g_mic_task = xTaskGetCurrentTaskHandle();
    g_mic_ready = true;
    constexpr int count = 320;
    std::int16_t samples[count];
    for (;;) {
        std::size_t got = 0;
        if (i2s_channel_read(rx, samples, sizeof(samples), &got, 200) == ESP_OK && got == sizeof(samples)) {
            std::int64_t sum = 0, sq = 0;
            for (int i = 0; i < count; ++i) {
                sum += samples[i];
                sq += static_cast<std::int64_t>(samples[i]) * samples[i];
            }
            g_mic_rms = std::sqrt(static_cast<double>(count * sq - sum * sum)) / (count * 32768.0);
        } else {
            g_mic_rms = NAN;
        }
        vTaskDelay(pdMS_TO_TICKS(250));
    }
}

// ---------------------------------------------------------------- LoRa RX
bool init_key() {
    std::uint8_t key[32]{};
    std::size_t key_len = 0;
    if (!x1::expand_psk(LORA_PSK, sizeof(LORA_PSK), key, key_len)) return false;
    g_expected_hash = 0;
    for (const char *p = LORA_CHANNEL_NAME; *p != '\0'; ++p) g_expected_hash ^= static_cast<std::uint8_t>(*p);
    for (std::size_t i = 0; i < key_len; ++i) g_expected_hash ^= key[i];
    const int st = mbedtls_aes_setkey_enc(&g_aes, key, static_cast<unsigned>(key_len * 8));
    volatile std::uint8_t *wipe = key;
    for (std::size_t i = 0; i < sizeof(key); ++i) wipe[i] = 0;
    return st == 0;
}

void store_lock() { xSemaphoreTake(g_store_mutex, portMAX_DELAY); }
void store_unlock() { xSemaphoreGive(g_store_mutex); }

void process_packet(const Sx1262Packet &pkt) {
    store_lock();
    g_store.record_rx();
    store_unlock();
    const std::size_t len = pkt.len;
    if (len < x1::LORA_HEADER_SIZE) {
        store_lock(); g_store.record_error(x1::DecodeError::Header); store_unlock();
        return;
    }
    x1::LoRaHeader header;
    if (!x1::parse_lora_header(pkt.data, len, header)) {
        store_lock(); g_store.record_error(x1::DecodeError::Header); store_unlock();
        return;
    }
    if (header.channel_hash != g_expected_hash) {
        store_lock(); g_store.record_error(x1::DecodeError::Channel); store_unlock();
        return;
    }
    std::uint8_t nonce[16]{}, stream_block[16]{}, plain[x1::MAX_DATA_SIZE]{};
    x1::build_meshtastic_nonce(header.packet_id, header.from, nonce);
    std::size_t nc_off = 0;
    // AES-CTR is unauthenticated: a decodable protobuf is not proof of sender identity.
    if (!g_aes_ready || mbedtls_aes_crypt_ctr(&g_aes, len - x1::LORA_HEADER_SIZE, &nc_off, nonce, stream_block,
                                              pkt.data + x1::LORA_HEADER_SIZE, plain) != 0) {
        store_lock(); g_store.record_error(x1::DecodeError::Decrypt); store_unlock();
        return;
    }
    x1::DecodedData decoded;
    const x1::DecodeError err = x1::decode_meshtastic_data(plain, len - x1::LORA_HEADER_SIZE, decoded);
    if (err != x1::DecodeError::None) {
        store_lock(); g_store.record_error(err); store_unlock();
        return;
    }
    const time_t now = time(nullptr);
    const std::uint64_t seen = now >= 1700000000 ? static_cast<std::uint64_t>(now) : 0;
    store_lock();
    g_store.observe(header, decoded, pkt.rssi, pkt.snr, seen);
    store_unlock();
}

void lora_task(void *) {
    std::uint32_t last_init = 0;
    for (;;) {
        if (!sx1262_rx_ready()) {
            const std::uint32_t now = static_cast<std::uint32_t>(esp_timer_get_time() / 1000);
            if (last_init == 0 || now - last_init >= 10000U) {
                last_init = now ? now : 1;
                const bool ok = g_aes_ready && sx1262_rx_init();
                store_lock();
                g_store.stats().radio_ready = ok;
                if (!ok && g_aes_ready) g_store.record_error(x1::DecodeError::Radio);
                store_unlock();
            }
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }
        sx1262_rx_wait(1000);  // ISR wake-up, or 1 s polling fallback
        for (;;) {
            Sx1262Packet pkt;
            bool radio_err = false;
            if (sx1262_rx_read_packet(pkt, &radio_err)) {
                process_packet(pkt);
                continue;
            }
            if (radio_err) {
                store_lock(); g_store.record_error(x1::DecodeError::Radio); store_unlock();
            }
            break;
        }
    }
}

// ---------------------------------------------------------------- HTTP
struct ChunkCtx { httpd_req_t *req; };
bool chunk_sink(const char *text, std::size_t len, void *ctx) {
    return httpd_resp_send_chunk(static_cast<ChunkCtx *>(ctx)->req, text, static_cast<ssize_t>(len)) == ESP_OK;
}

esp_err_t lora_metrics_handler(httpd_req_t *req) {
    if (!tailnet_only_allowed(req)) return send_forbidden(req);
    // Copy the store (PSRAM) under the lock so slow network I/O never blocks the radio task.
    void *mem = heap_caps_malloc(sizeof(x1::NodeStore), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (mem == nullptr) mem = heap_caps_malloc(sizeof(x1::NodeStore), MALLOC_CAP_8BIT);
    if (mem == nullptr) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "out of memory");
        return ESP_FAIL;
    }
    store_lock();
    x1::NodeStore *snap = new (mem) x1::NodeStore(g_store);
    store_unlock();
    x1::FormatOptions opt;
    opt.gateway_id = g_gateway_id;
    opt.export_position = EXPORT_POSITION != 0;
    opt.uptime_seconds = uptime_seconds();
    httpd_resp_set_type(req, "text/plain; version=0.0.4; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    ChunkCtx ctx{req};
    const bool ok = x1::format_x1_metrics(*snap, opt, chunk_sink, &ctx);
    snap->~NodeStore();
    heap_caps_free(mem);
    if (!ok) return ESP_FAIL;  // abort without terminating chunk: scrape reads as failed
    return httpd_resp_send_chunk(req, nullptr, 0);
}

esp_err_t host_metrics_handler(httpd_req_t *req) {
    if (!tailnet_only_allowed(req)) return send_forbidden(req);
    bool radio_ready;
    store_lock();
    radio_ready = g_store.stats().radio_ready;
    store_unlock();
    wifi_ap_record_t ap{};
    const bool wifi_up = esp_wifi_sta_get_ap_info(&ap) == ESP_OK;
    const bool ts_up = g_ml != nullptr && microlink_is_connected(g_ml);
    char level[24] = "NaN";
    const double rms = g_mic_rms;
    if (std::isfinite(rms)) std::snprintf(level, sizeof(level), "%.6f", rms);
    char buf[3072];
    int n = std::snprintf(buf, sizeof(buf),
        "# TYPE esp32s3_uptime_seconds gauge\n"
        "esp32s3_uptime_seconds{gateway_id=\"%s\"} %llu\n"
        "# TYPE esp32s3_heap_free_bytes gauge\n"
        "esp32s3_heap_free_bytes{gateway_id=\"%s\"} %lu\n"
        "# TYPE esp32s3_heap_min_free_bytes gauge\n"
        "esp32s3_heap_min_free_bytes{gateway_id=\"%s\"} %lu\n"
        "# TYPE esp32s3_wifi_connected gauge\n"
        "esp32s3_wifi_connected{gateway_id=\"%s\"} %u\n"
        "# TYPE esp32s3_wifi_rssi_dbm gauge\n"
        "esp32s3_wifi_rssi_dbm{gateway_id=\"%s\"} %d\n"
        "# TYPE esp32s3_tailscale_connected gauge\n"
        "esp32s3_tailscale_connected{gateway_id=\"%s\"} %u\n"
        "# TYPE xiao_sense_microphone_rms_ratio gauge\n"
        "xiao_sense_microphone_rms_ratio %s\n"
        "# TYPE xiao_sense_camera_ready gauge\n"
        "xiao_sense_camera_ready %d\n"
        "# TYPE xiao_sense_lora_radio_ready gauge\n"
        "xiao_sense_lora_radio_ready %d\n"
        "# TYPE esp32_internal_heap_free_bytes gauge\n"
        "esp32_internal_heap_free_bytes{gateway_id=\"%s\"} %lu\n"
        "# TYPE esp32_internal_heap_min_free_bytes gauge\n"
        "esp32_internal_heap_min_free_bytes{gateway_id=\"%s\"} %lu\n"
        "# TYPE esp32_internal_heap_largest_block_bytes gauge\n"
        "esp32_internal_heap_largest_block_bytes{gateway_id=\"%s\"} %lu\n"
        "# TYPE esp32_psram_free_bytes gauge\n"
        "esp32_psram_free_bytes{gateway_id=\"%s\"} %lu\n"
        "# TYPE esp32_psram_min_free_bytes gauge\n"
        "esp32_psram_min_free_bytes{gateway_id=\"%s\"} %lu\n"
        "# TYPE esp32_psram_largest_block_bytes gauge\n"
        "esp32_psram_largest_block_bytes{gateway_id=\"%s\"} %lu\n"
        "# TYPE esp32_dma_heap_free_bytes gauge\n"
        "esp32_dma_heap_free_bytes{gateway_id=\"%s\"} %lu\n"
        "# TYPE esp32_task_stack_high_water_mark_bytes gauge\n",
        g_gateway_id, static_cast<unsigned long long>(uptime_seconds()),
        g_gateway_id, static_cast<unsigned long>(esp_get_free_heap_size()),
        g_gateway_id, static_cast<unsigned long>(esp_get_minimum_free_heap_size()),
        g_gateway_id, wifi_up ? 1U : 0U,
        g_gateway_id, wifi_up ? static_cast<int>(ap.rssi) : 0,
        g_gateway_id, ts_up ? 1U : 0U, level, g_camera_ready ? 1 : 0, radio_ready ? 1 : 0,
        g_gateway_id, static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
        g_gateway_id, static_cast<unsigned long>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
        g_gateway_id, static_cast<unsigned long>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
        g_gateway_id, static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
        g_gateway_id, static_cast<unsigned long>(heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM)),
        g_gateway_id, static_cast<unsigned long>(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM)),
        g_gateway_id, static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_DMA)));
    if (n < 0 || static_cast<std::size_t>(n) >= sizeof(buf)) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "metrics buffer overflow");
        return ESP_FAIL;
    }
    struct TaskMetric { const char *name; TaskHandle_t handle; };
    const TaskMetric tasks[] = {
        {"lora_rx", g_lora_task},
        {"mic_sampler", g_mic_task},
        {"wifi_rr", g_wifi_task},
        {"httpd_80", xTaskGetCurrentTaskHandle()},
    };
    for (const TaskMetric &t : tasks) {
        if (t.handle == nullptr) continue;
        const unsigned long hwm_bytes =
            static_cast<unsigned long>(uxTaskGetStackHighWaterMark(t.handle)) * sizeof(StackType_t);
        const int m = std::snprintf(buf + n, sizeof(buf) - static_cast<std::size_t>(n),
            "esp32_task_stack_high_water_mark_bytes{gateway_id=\"%s\",task=\"%s\"} %lu\n",
            g_gateway_id, t.name, hwm_bytes);
        if (m < 0 || static_cast<std::size_t>(m) >= sizeof(buf) - static_cast<std::size_t>(n)) {
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "metrics buffer overflow");
            return ESP_FAIL;
        }
        n += m;
    }
    httpd_resp_set_type(req, "text/plain; version=0.0.4; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, buf, n);
}

esp_err_t snapshot_handler(httpd_req_t *req) {
    if (!tailnet_only_allowed(req)) return send_forbidden(req);
    camera_fb_t *fb = g_camera_ready ? esp_camera_fb_get() : nullptr;
    if (fb == nullptr) {
        httpd_resp_set_status(req, "503 Service Unavailable");
        return httpd_resp_sendstr(req, "Camera capture unavailable\n");
    }
    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    const esp_err_t r = httpd_resp_send(req, reinterpret_cast<const char *>(fb->buf), static_cast<ssize_t>(fb->len));
    esp_camera_fb_return(fb);
    return r;
}

httpd_handle_t start_server(std::uint16_t port, std::uint16_t ctrl_port, bool host_side) {
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = port;
    cfg.ctrl_port = ctrl_port;
    cfg.max_open_sockets = 4;
    cfg.lru_purge_enable = true;
    cfg.stack_size = 8192;
    httpd_handle_t h = nullptr;
    if (httpd_start(&h, &cfg) != ESP_OK) {
        ESP_LOGE(TAG, "httpd_start(:%u) failed", port);
        return nullptr;
    }
    httpd_uri_t metrics{};
    metrics.uri = "/metrics";
    metrics.method = HTTP_GET;
    metrics.handler = host_side ? host_metrics_handler : lora_metrics_handler;
    httpd_register_uri_handler(h, &metrics);
    if (host_side) {
        httpd_uri_t snap{};
        snap.uri = "/snapshot.jpg";
        snap.method = HTTP_GET;
        snap.handler = snapshot_handler;
        httpd_register_uri_handler(h, &snap);
    }
    ESP_LOGI(TAG, "HTTP server on :%u (tailnet-only=%d)", port, ALLOW_LAN_HTTP == 0 ? 1 : 0);
    return h;
}
}  // namespace

extern "C" void app_main(void) {
    esp_err_t nv = nvs_flash_init();
    if (nv == ESP_ERR_NVS_NO_FREE_PAGES || nv == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        nv = nvs_flash_init();
    }
    ESP_ERROR_CHECK(nv);

    std::uint8_t mac[6]{};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    std::snprintf(g_gateway_id, sizeof(g_gateway_id), "esp32s3-%02x%02x%02x%02x%02x%02x", mac[0], mac[1], mac[2],
                  mac[3], mac[4], mac[5]);

    g_store_mutex = xSemaphoreCreateMutex();
    mbedtls_aes_init(&g_aes);
    g_aes_ready = init_key();
    if (!g_aes_ready) ESP_LOGE(TAG, "LoRa disabled: invalid PSK configuration");
    if (!g_store.set_allowlist(ALLOWED_NODE_IDS, ALLOWED_NODE_COUNT)) {
        ESP_LOGE(TAG, "Invalid allowlist: node ingestion is fail-closed");
    }

    g_camera_ready = start_camera();
    xTaskCreate(mic_task, "pdm_mic", 4096, nullptr, 3, nullptr);
    if (xTaskCreate(lora_task, "lora_rx", 6144, nullptr, 6, &g_lora_task) != pdPASS) {
        g_lora_task = nullptr;
    }

    if (!wifi_start()) ESP_LOGE(TAG, "Wi-Fi start failed");
    start_server(80, 32768, true);
    start_server(9102, 32769, false);
    ESP_LOGI(TAG, "Running; gateway_id=%s", g_gateway_id);
}
