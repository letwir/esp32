// Modular example: every feature is selected in app_config.h (FEAT_* switches).
#include "app_config.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#include "secrets.example.h"
#endif

#ifndef FEAT_CHIP_TEMP
#define FEAT_CHIP_TEMP 1
#endif
#ifndef FEAT_METRIC_HEAP_TOTAL
#define FEAT_METRIC_HEAP_TOTAL 1
#endif
#ifndef FEAT_METRIC_RESET_REASON
#define FEAT_METRIC_RESET_REASON 1
#endif
#ifndef FEAT_METRIC_CPU_FREQ
#define FEAT_METRIC_CPU_FREQ 1
#endif
#ifndef FEAT_METRIC_TASKS_COUNT
#define FEAT_METRIC_TASKS_COUNT 1
#endif
#ifndef FEAT_METRIC_NVS_STATS
#define FEAT_METRIC_NVS_STATS 1
#endif
#ifndef FEAT_METRIC_BUILD_INFO
#define FEAT_METRIC_BUILD_INFO 1
#endif
#ifndef FEAT_METRIC_WIFI_DETAIL
#define FEAT_METRIC_WIFI_DETAIL 1
#endif
#ifndef FEAT_LWIP_STATS
#define FEAT_LWIP_STATS 0
#endif
#ifndef FEAT_WIFI_CSI
#define FEAT_WIFI_CSI 0
#endif

#ifndef ALLOW_LAN_HTTP
#define ALLOW_LAN_HTTP 0
#endif
#ifndef EXPORT_POSITION
#define EXPORT_POSITION 0
#endif
#ifndef I2C_SDA_PIN
#define I2C_SDA_PIN 5
#endif
#ifndef I2C_SCL_PIN
#define I2C_SCL_PIN 6
#endif
#ifndef BME280_I2C_ADDR
#define BME280_I2C_ADDR 0
#endif
#ifndef BH1750_I2C_ADDR
#define BH1750_I2C_ADDR 0
#endif

#include "esp_log.h"
#include "nvs_flash.h"

#include "feat_metrics_httpd.h"
#include "feat_wifi_multi.h"
#if FEAT_WIFI_CSI
#include "feat_wifi_csi.h"
#endif
#if FEAT_TAILSCALE
#include "feat_tailscale.h"
#endif
#if FEAT_CAMERA
#include "feat_sense_camera.h"
#endif
#if FEAT_MIC
#include "feat_sense_mic.h"
#endif
#if FEAT_LORA_X1_RX
#include "feat_lora_x1_rx.h"
#endif
#if FEAT_BME280 || FEAT_BH1750 || FEAT_CHIP_TEMP
#include "feat_i2c_sensors.h"
#endif

static const char *TAG = "app";
#if FEAT_WIFI_CSI
static bool wifi_csi_stats_read(feat_metrics_wifi_csi_stats_t *out) {
    if (out == nullptr) return false;
    feat_wifi_csi_stats_t stats{};
    const bool ok = feat_wifi_csi_read_stats(&stats);
    out->ready = stats.ready; out->frames_total = stats.frames_total;
    out->amplitude_mean = stats.amplitude_mean; out->motion_score = stats.motion_score;
    out->motion_score_max = stats.motion_score_max; out->motion_score_stddev = stats.motion_score_stddev;
    out->amplitude_variance = stats.amplitude_variance;
    out->motion_peak_timestamp_seconds = stats.motion_peak_timestamp_seconds;
    out->src_count = stats.src_count;
    for (std::size_t i = 0; i < stats.src_count && i < FEAT_METRICS_WIFI_CSI_MAX_KNOWN_MACS; ++i) {
        for (std::size_t j = 0; j < 6; ++j) out->src_counts[i].mac[j] = stats.src_counts[i].mac[j];
        out->src_counts[i].frames = stats.src_counts[i].frames;
    }
    return ok;
}
#endif

#if FEAT_TAILSCALE
static void on_wifi_up(bool reconnect, void *) { feat_tailscale_on_wifi_up(reconnect); }
static void on_wifi_tick(void *) { feat_tailscale_poll(); }
static bool ts_connected() { return feat_tailscale_connected(); }
#endif

extern "C" void app_main(void) {
    esp_err_t nv = nvs_flash_init();
    if (nv == ESP_ERR_NVS_NO_FREE_PAGES || nv == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        nv = nvs_flash_init();
    }
    ESP_ERROR_CHECK(nv);

    feat_metrics_httpd_config_t http = feat_metrics_httpd_config_defaults();
    http.enable_heap_total = FEAT_METRIC_HEAP_TOTAL != 0;
    http.enable_reset_reason = FEAT_METRIC_RESET_REASON != 0;
    http.enable_cpu_freq = FEAT_METRIC_CPU_FREQ != 0;
    http.enable_tasks_count = FEAT_METRIC_TASKS_COUNT != 0;
    http.enable_nvs_stats = FEAT_METRIC_NVS_STATS != 0;
    http.enable_build_info = FEAT_METRIC_BUILD_INFO != 0;
    http.enable_wifi_detail = FEAT_METRIC_WIFI_DETAIL != 0;
    http.enable_lwip_stats = FEAT_LWIP_STATS != 0;
#if FEAT_METRIC_WIFI_DETAIL
    http.wifi_disconnects = feat_wifi_multi_disconnect_count;
#endif
#if FEAT_WIFI_CSI
    http.wifi_csi_read = feat_wifi_csi_read;
    http.wifi_csi_stats_read = wifi_csi_stats_read;
#endif
    http.tasks[http.task_count++] = {"wifi_rr", feat_wifi_multi_task};

#if FEAT_CAMERA
    feat_sense_camera_init();
    http.camera_ready = feat_sense_camera_ready;
    http.snapshot_handler = feat_sense_camera_snapshot_handler;
#endif
#if FEAT_MIC
    feat_sense_mic_start();
    http.mic_rms = feat_sense_mic_rms;
    http.tasks[http.task_count++] = {"mic_sampler", feat_sense_mic_task};
#endif
#if FEAT_BME280 || FEAT_BH1750
    if (feat_i2c_bus_init(I2C_SDA_PIN, I2C_SCL_PIN, 100000)) {
#if FEAT_BME280
        if (feat_bme280_init(BME280_I2C_ADDR)) http.bme280_read = feat_bme280_read;
#endif
#if FEAT_BH1750
        if (feat_bh1750_init(BH1750_I2C_ADDR)) http.bh1750_read = feat_bh1750_read;
#endif
    }
#endif
#if FEAT_CHIP_TEMP
    if (feat_chip_temp_init()) http.chip_temp_read = feat_chip_temp_read;
#endif
#if FEAT_LORA_X1_RX
    static const std::uint8_t psk[] = LORA_PSK;
    feat_lora_x1_rx_config_t lora{};
    lora.psk = psk;
    lora.psk_len = sizeof(psk);
    lora.channel_name = LORA_CHANNEL_NAME;
    lora.allowed_node_ids = ALLOWED_NODE_IDS;
    lora.allowed_node_count = ALLOWED_NODE_COUNT;
    lora.gateway_id = feat_metrics_httpd_gateway_id();
    lora.export_position = EXPORT_POSITION != 0;
    feat_lora_x1_rx_start(&lora);
    http.lora_ready = feat_lora_x1_rx_radio_ready;
    http.lora_metrics_handler = feat_lora_x1_rx_metrics_handler;
    http.tasks[http.task_count++] = {"lora_rx", feat_lora_x1_rx_task};
#endif

    feat_wifi_multi_config_t wifi{};
    wifi.ssid[0] = WIFI_SSID_1;  wifi.password[0] = WIFI_PASSWORD_1;
    wifi.ssid[1] = WIFI_SSID_2;  wifi.password[1] = WIFI_PASSWORD_2;
    wifi.ssid[2] = WIFI_SSID_3;  wifi.password[2] = WIFI_PASSWORD_3;
    wifi.ntp_server = NTP_SERVER;
#if FEAT_TAILSCALE
    feat_tailscale_config_t ts{};
#ifdef TAILSCALE_HOSTNAME_OVERRIDE
    ts.hostname = TAILSCALE_HOSTNAME_OVERRIDE;
#else
    ts.hostname = TAILSCALE_HOSTNAME;
#endif
    ESP_LOGI(TAG, "Tailscale hostname: %s", ts.hostname);
    ts.auth_key = TAILSCALE_AUTH_KEY;  // never logged
    ts.priority_peer_ip = TAILSCALE_PRIORITY_PEER_IP;
    feat_tailscale_init(&ts);
    wifi.on_got_ip = on_wifi_up;
    wifi.on_tick = on_wifi_tick;
    http.tailscale_connected = ts_connected;
#if ALLOW_LAN_HTTP == 0
    http.access_check = feat_tailscale_http_tailnet_only;  // getsockname == Tailscale IP
#endif
#endif
    if (!feat_wifi_multi_start(&wifi)) ESP_LOGE(TAG, "Wi-Fi start failed");
#if FEAT_WIFI_CSI
    if (!feat_wifi_csi_start()) ESP_LOGW(TAG, "Passive Wi-Fi CSI unavailable (check CONFIG_ESP_WIFI_CSI_ENABLED)");
#endif
    feat_metrics_httpd_start(&http);
    ESP_LOGI(TAG, "Running; gateway_id=%s", feat_metrics_httpd_gateway_id());
}
