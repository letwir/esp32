#ifndef FEAT_LORA_X1_RX_H
#define FEAT_LORA_X1_RX_H
// SenseCAP X1 / Meshtastic LoRa receiver (Wio-SX1262 on XIAO ESP32-S3 D0-D10).
// STRICTLY RX-ONLY: this component never transmits.
#include <cstddef>
#include <cstdint>

#include "esp_err.h"
#include "esp_http_server.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#ifndef LORA_TX_ENABLED
#define LORA_TX_ENABLED 0
#endif
#if LORA_TX_ENABLED != 0
#error "feat_lora_x1_rx is strictly RX-only; LoRa TX must remain disabled"
#endif

struct feat_lora_x1_rx_config_t {
    const std::uint8_t *psk;  // 1 (default shorthand), 16 or 32 raw bytes (copied/expanded)
    std::size_t psk_len;
    const char *channel_name;  // e.g. "LongFast"
    const std::uint32_t *allowed_node_ids;  // empty allowlist permits up to 16 nodes
    std::size_t allowed_node_count;
    const char *gateway_id;  // label value for exported metrics (copied)
    bool export_position;
};

// Creates the node store + AES context and starts the RX task.
bool feat_lora_x1_rx_start(const feat_lora_x1_rx_config_t *cfg);
// nullptr until the task has been created.
TaskHandle_t feat_lora_x1_rx_task();
// True once the SX1262 answered and continuous RX is armed.
bool feat_lora_x1_rx_radio_ready();
// HTTP handler body for :9102/metrics. Copies the store under a mutex, then streams the
// Prometheus text with `ingest_path="esp32_lora"`. Applies no access control itself.
esp_err_t feat_lora_x1_rx_metrics_handler(httpd_req_t *req);

#endif
