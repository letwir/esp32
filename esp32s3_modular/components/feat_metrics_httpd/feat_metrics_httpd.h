#ifndef FEAT_METRICS_HTTPD_H
#define FEAT_METRICS_HTTPD_H
// Prometheus HTTP exporters.
//   :80   /metrics (host: uptime, wifi, tailscale, 8 heap/PSRAM/DMA/stack metrics, optional
//         camera/mic/lora_ready) and optional /snapshot.jpg
//   :9102 /metrics (optional, X1 LoRa RX only)
// Optional features are wired through callbacks, so this component has no hard dependency
// on camera / mic / LoRa / Tailscale.
#include <cstddef>
#include <cstdint>

#include "esp_err.h"
#include "esp_http_server.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

typedef TaskHandle_t (*feat_metrics_task_getter_t)(void);
typedef bool (*feat_metrics_bool_fn_t)(void);
typedef double (*feat_metrics_double_fn_t)(void);
typedef std::uint32_t (*feat_metrics_uint32_fn_t)(void);
// false => unavailable; ready=false => enabled but no sample yet. No CSI component dependency.
typedef bool (*feat_metrics_wifi_csi_fn_t)(bool *ready, std::uint32_t *frames_total,
                                           float *amplitude_mean, float *motion_score);
struct feat_metrics_wifi_csi_src_count_t { std::uint8_t mac[6]; std::uint32_t frames; };
constexpr std::size_t FEAT_METRICS_WIFI_CSI_MAX_KNOWN_MACS = 8;
struct feat_metrics_wifi_csi_stats_t {
    bool ready;
    std::uint32_t frames_total;
    float amplitude_mean;
    float motion_score;
    float motion_score_max;
    float motion_score_stddev;
    float amplitude_variance;
    double motion_peak_timestamp_seconds;
    feat_metrics_wifi_csi_src_count_t src_counts[FEAT_METRICS_WIFI_CSI_MAX_KNOWN_MACS];
    std::size_t src_count;
};
typedef bool (*feat_metrics_wifi_csi_stats_fn_t)(feat_metrics_wifi_csi_stats_t *out);
// Sensor readers: return false (outputs NAN) when the sensor is absent => metric omitted.
typedef bool (*feat_metrics_bme280_fn_t)(float *temperature_c, float *humidity_pct, float *pressure_hpa);
typedef bool (*feat_metrics_float_fn_t)(float *value);
// Return false => 403. Typically feat_tailscale_http_tailnet_only (ALLOW_LAN_HTTP == 0).
typedef bool (*feat_metrics_access_fn_t)(httpd_req_t *req);
typedef esp_err_t (*feat_metrics_handler_fn_t)(httpd_req_t *req);

struct feat_metrics_task_t {
    const char *name;
    feat_metrics_task_getter_t get;  // may return nullptr (task not running): metric skipped
};

constexpr std::size_t FEAT_METRICS_MAX_TASKS = 8;

struct feat_metrics_httpd_config_t {
    std::uint16_t host_port;  // 0 => 80
    std::uint16_t lora_port;  // 0 => 9102
    feat_metrics_access_fn_t access_check;  // null => no access control (LAN open)
    feat_metrics_bool_fn_t tailscale_connected;  // null => metric omitted
    feat_metrics_bool_fn_t camera_ready;         // null => metric omitted
    feat_metrics_double_fn_t mic_rms;            // null => metric omitted
    feat_metrics_bool_fn_t lora_ready;           // null => metric omitted
    feat_metrics_bme280_fn_t bme280_read;        // null => esp32_temperature/humidity/pressure omitted
    feat_metrics_float_fn_t bh1750_read;         // null => esp32_illuminance_lux omitted
    feat_metrics_float_fn_t chip_temp_read;      // null => esp32_chip_temperature_celsius omitted
    feat_metrics_handler_fn_t snapshot_handler;  // non-null => /snapshot.jpg on host port
    feat_metrics_handler_fn_t lora_metrics_handler;  // non-null => start the :9102 server
    feat_metrics_task_t tasks[FEAT_METRICS_MAX_TASKS];
    std::size_t task_count;
    bool enable_heap_total;
    bool enable_reset_reason;
    bool enable_cpu_freq;
    bool enable_tasks_count;
    bool enable_nvs_stats;
    bool enable_build_info;
    bool enable_wifi_detail;
    bool enable_lwip_stats;  // also requires CONFIG_LWIP_STATS
    feat_metrics_uint32_fn_t wifi_disconnects;  // null => metric omitted; gated by enable_wifi_detail
    feat_metrics_wifi_csi_fn_t wifi_csi_read;   // null => legacy CSI metrics omitted
    feat_metrics_wifi_csi_stats_fn_t wifi_csi_stats_read;  // null => extended CSI metrics omitted
};

// Low-load additions default ON; LwIP statistics default OFF. Callbacks remain null.
feat_metrics_httpd_config_t feat_metrics_httpd_config_defaults();

// "esp32s3-<mac hex>"; valid before and after start.
const char *feat_metrics_httpd_gateway_id();
bool feat_metrics_httpd_start(const feat_metrics_httpd_config_t *cfg);

#endif
