#include "feat_lora_x1_rx.h"

#include <cstring>
#include <ctime>
#include <new>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/semphr.h"
#include "mbedtls/aes.h"
#include "meshtastic_lora_decoder.h"
#include "sx1262_rx.h"

namespace {
const char *TAG = "lora_x1";

x1::NodeStore g_store;
SemaphoreHandle_t g_store_mutex = nullptr;
mbedtls_aes_context g_aes;
bool g_aes_ready = false;
std::uint8_t g_expected_hash = 0;
TaskHandle_t g_task = nullptr;
char g_gateway_id[32] = "unknown";
bool g_export_position = false;

bool init_key(const std::uint8_t *psk, std::size_t psk_len, const char *channel) {
    std::uint8_t key[32]{};
    std::size_t key_len = 0;
    if (psk == nullptr || !x1::expand_psk(psk, psk_len, key, key_len)) return false;
    g_expected_hash = 0;
    for (const char *p = channel; p != nullptr && *p != '\0'; ++p) g_expected_hash ^= static_cast<std::uint8_t>(*p);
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

bool chunk_sink(const char *text, std::size_t len, void *ctx) {
    return httpd_resp_send_chunk(static_cast<httpd_req_t *>(ctx), text, static_cast<ssize_t>(len)) == ESP_OK;
}
}  // namespace

bool feat_lora_x1_rx_start(const feat_lora_x1_rx_config_t *cfg) {
    if (cfg == nullptr || g_store_mutex != nullptr) return false;
    if (cfg->gateway_id != nullptr) {
        std::strncpy(g_gateway_id, cfg->gateway_id, sizeof(g_gateway_id) - 1);
        g_gateway_id[sizeof(g_gateway_id) - 1] = '\0';
    }
    g_export_position = cfg->export_position;
    g_store_mutex = xSemaphoreCreateMutex();
    if (g_store_mutex == nullptr) return false;
    mbedtls_aes_init(&g_aes);
    g_aes_ready = init_key(cfg->psk, cfg->psk_len, cfg->channel_name);
    if (!g_aes_ready) ESP_LOGE(TAG, "LoRa disabled: invalid PSK configuration");
    if (!g_store.set_allowlist(cfg->allowed_node_ids, cfg->allowed_node_count)) {
        ESP_LOGE(TAG, "Invalid allowlist: node ingestion is fail-closed");
    }
    if (xTaskCreate(lora_task, "lora_rx", 6144, nullptr, 6, &g_task) != pdPASS) {
        g_task = nullptr;
        return false;
    }
    return true;
}

TaskHandle_t feat_lora_x1_rx_task() { return g_task; }

bool feat_lora_x1_rx_radio_ready() {
    if (g_store_mutex == nullptr) return false;
    store_lock();
    const bool r = g_store.stats().radio_ready;
    store_unlock();
    return r;
}

esp_err_t feat_lora_x1_rx_metrics_handler(httpd_req_t *req) {
    if (g_store_mutex == nullptr) {
        httpd_resp_set_status(req, "503 Service Unavailable");
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_sendstr(req, "lora not started\n");
    }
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
    opt.export_position = g_export_position;
    opt.uptime_seconds = static_cast<std::uint64_t>(esp_timer_get_time()) / 1000000ULL;
    httpd_resp_set_type(req, "text/plain; version=0.0.4; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    const bool ok = x1::format_x1_metrics(*snap, opt, chunk_sink, req);
    snap->~NodeStore();
    heap_caps_free(mem);
    if (!ok) return ESP_FAIL;  // abort without terminating chunk: scrape reads as failed
    return httpd_resp_send_chunk(req, nullptr, 0);
}
