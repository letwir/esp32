#include "feat_metrics_httpd.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>

#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_private/esp_clk.h"
#include "nvs.h"
#include "sdkconfig.h"
#if CONFIG_LWIP_STATS
#include "lwip/stats.h"
#include "lwip/tcpip.h"
#endif

namespace {
const char *TAG = "metrics_httpd";
feat_metrics_httpd_config_t g_cfg{};
char g_gateway_id[32]{};

std::uint64_t uptime_seconds() { return static_cast<std::uint64_t>(esp_timer_get_time()) / 1000000ULL; }

bool allowed(httpd_req_t *req) { return g_cfg.access_check == nullptr || g_cfg.access_check(req); }

esp_err_t forbidden(httpd_req_t *req) {
    httpd_resp_set_status(req, "403 Forbidden");
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_sendstr(req, "403 Forbidden: Tailnet access only\n");
}

struct Buf {
    char *p;
    std::size_t cap;
    std::size_t n;
    bool ok;
};

__attribute__((format(printf, 2, 3))) void put(Buf &b, const char *fmt, ...) {
    if (!b.ok) return;
    va_list ap;
    va_start(ap, fmt);
    const int m = std::vsnprintf(b.p + b.n, b.cap - b.n, fmt, ap);
    va_end(ap);
    if (m < 0 || static_cast<std::size_t>(m) >= b.cap - b.n) {
        b.ok = false;
        return;
    }
    b.n += static_cast<std::size_t>(m);
}

unsigned long ul(std::size_t v) { return static_cast<unsigned long>(v); }

void label(Buf &b, const char *s) {
    put(b, "\"");
    for (; *s != '\0'; ++s) {
        if (*s == '\\' || *s == '"') put(b, "\\%c", *s);
        else if (*s == '\n') put(b, "\\n");
        else put(b, "%c", *s);
    }
    put(b, "\"");
}

const char *reset_reason_name(esp_reset_reason_t reason) {
    switch (reason) {
        case ESP_RST_POWERON: return "poweron";
        case ESP_RST_EXT: return "external";
        case ESP_RST_SW: return "software";
        case ESP_RST_PANIC: return "panic";
        case ESP_RST_INT_WDT: return "interrupt_wdt";
        case ESP_RST_TASK_WDT: return "task_wdt";
        case ESP_RST_WDT: return "watchdog";
        case ESP_RST_DEEPSLEEP: return "deep_sleep";
        case ESP_RST_BROWNOUT: return "brownout";
        case ESP_RST_SDIO: return "sdio";
        case ESP_RST_USB: return "usb";
        case ESP_RST_JTAG: return "jtag";
        case ESP_RST_EFUSE: return "efuse";
        case ESP_RST_PWR_GLITCH: return "power_glitch";
        case ESP_RST_CPU_LOCKUP: return "cpu_lockup";
        default: return "unknown";
    }
}

#if CONFIG_LWIP_STATS
struct LwipSnapshot {
#if IP_STATS
    stats_proto ip;
#endif
#if TCP_STATS
    stats_proto tcp;
#endif
#if UDP_STATS
    stats_proto udp;
#endif
};

void copy_lwip_stats(void *ctx) {
    auto &s = *static_cast<LwipSnapshot *>(ctx);
    (void)s;
#if IP_STATS
    s.ip = lwip_stats.ip;
#endif
#if TCP_STATS
    s.tcp = lwip_stats.tcp;
#endif
#if UDP_STATS
    s.udp = lwip_stats.udp;
#endif
}

void put_lwip_proto(Buf &b, const char *gw, const char *protocol, const stats_proto &s) {
    // Raw lwIP counters may wrap at 16 bits; export snapshots as gauges, not Prometheus counters.
    put(b, "esp32_lwip_packets{gateway_id=\"%s\",protocol=\"%s\",direction=\"tx\"} %lu\n"
           "esp32_lwip_packets{gateway_id=\"%s\",protocol=\"%s\",direction=\"rx\"} %lu\n"
           "esp32_lwip_drops{gateway_id=\"%s\",protocol=\"%s\"} %lu\n"
           "esp32_lwip_errors{gateway_id=\"%s\",protocol=\"%s\"} %lu\n",
        gw, protocol, ul(s.xmit), gw, protocol, ul(s.recv), gw, protocol, ul(s.drop), gw, protocol, ul(s.err));
}
#endif

void low_load_metrics(Buf &b, const char *gw, bool wifi_up, const wifi_ap_record_t &ap) {
    if (g_cfg.enable_heap_total) {
        put(b, "# TYPE esp32_internal_heap_total_bytes gauge\nesp32_internal_heap_total_bytes{gateway_id=\"%s\"} %lu\n",
            gw, ul(heap_caps_get_total_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)));
        put(b, "# TYPE esp32_psram_total_bytes gauge\nesp32_psram_total_bytes{gateway_id=\"%s\"} %lu\n",
            gw, ul(heap_caps_get_total_size(MALLOC_CAP_SPIRAM)));
        put(b, "# TYPE esp32_dma_heap_total_bytes gauge\nesp32_dma_heap_total_bytes{gateway_id=\"%s\"} %lu\n",
            gw, ul(heap_caps_get_total_size(MALLOC_CAP_DMA)));
    }
    if (g_cfg.enable_reset_reason) {
        const esp_reset_reason_t reason = esp_reset_reason();
        put(b, "# TYPE esp32_reset_reason gauge\nesp32_reset_reason{gateway_id=\"%s\"} %d\n", gw,
            static_cast<int>(reason));
        put(b, "# TYPE esp32_reset_reason_info gauge\nesp32_reset_reason_info{gateway_id=\"%s\",reason=\"%s\"} 1\n",
            gw, reset_reason_name(reason));
    }
    if (g_cfg.enable_cpu_freq)
        put(b, "# TYPE esp32_cpu_freq_hz gauge\nesp32_cpu_freq_hz{gateway_id=\"%s\"} %d\n", gw, esp_clk_cpu_freq());
    if (g_cfg.enable_tasks_count)
        put(b, "# TYPE esp32_tasks_count gauge\nesp32_tasks_count{gateway_id=\"%s\"} %lu\n", gw,
            static_cast<unsigned long>(uxTaskGetNumberOfTasks()));
    if (g_cfg.enable_nvs_stats) {
        nvs_stats_t stats{};
        if (nvs_get_stats(nullptr, &stats) == ESP_OK) {
            put(b, "# TYPE esp32_nvs_entries_used gauge\nesp32_nvs_entries_used{gateway_id=\"%s\"} %lu\n", gw,
                ul(stats.used_entries));
            put(b, "# TYPE esp32_nvs_entries_free gauge\nesp32_nvs_entries_free{gateway_id=\"%s\"} %lu\n", gw,
                ul(stats.free_entries));
            put(b, "# TYPE esp32_nvs_entries_total gauge\nesp32_nvs_entries_total{gateway_id=\"%s\"} %lu\n", gw,
                ul(stats.total_entries));
        }
    }
    if (g_cfg.enable_build_info) {
        const esp_app_desc_t *app = esp_app_get_description();
        esp_chip_info_t chip{};
        esp_chip_info(&chip);
        put(b, "# TYPE esp32_build_info gauge\nesp32_build_info{gateway_id=\"%s\",app_version=", gw);
        label(b, app->version);
        put(b, ",idf_version=");
        label(b, app->idf_ver);
        put(b, ",chip_rev=\"%u\"} 1\n", static_cast<unsigned>(chip.revision));
    }
    if (g_cfg.enable_wifi_detail) {
        // AP capability flags, not a claim about each packet's negotiated PHY rate.
        if (wifi_up) {
            put(b, "# TYPE esp32s3_wifi_channel gauge\nesp32s3_wifi_channel{gateway_id=\"%s\"} %u\n", gw,
                static_cast<unsigned>(ap.primary));
            wifi_bandwidth_t bw{};
            if (esp_wifi_get_bandwidth(WIFI_IF_STA, &bw) == ESP_OK)
                put(b, "# TYPE esp32s3_wifi_bandwidth_mhz gauge\nesp32s3_wifi_bandwidth_mhz{gateway_id=\"%s\"} %u\n",
                    gw, bw == WIFI_BW_HT40 ? 40U : 20U);
            const char *phy = ap.phy_11n ? "802.11n" : ap.phy_11g ? "802.11g" : ap.phy_11b ? "802.11b" : "unknown";
            put(b, "# TYPE esp32s3_wifi_phy_info gauge\nesp32s3_wifi_phy_info{gateway_id=\"%s\",phy=\"%s\"} 1\n", gw, phy);
        }
        std::int8_t power = 0;
        if (esp_wifi_get_max_tx_power(&power) == ESP_OK)
            put(b, "# TYPE esp32s3_wifi_tx_power_dbm gauge\nesp32s3_wifi_tx_power_dbm{gateway_id=\"%s\"} %.2f\n", gw,
                static_cast<double>(power) / 4.0);
        if (g_cfg.wifi_disconnects != nullptr)
            put(b, "# TYPE esp32s3_wifi_disconnects_total counter\nesp32s3_wifi_disconnects_total{gateway_id=\"%s\"} %lu\n",
                gw, static_cast<unsigned long>(g_cfg.wifi_disconnects()));
    }
#if CONFIG_LWIP_STATS
    if (g_cfg.enable_lwip_stats) {
        LwipSnapshot stats{};
        // Synchronous core callback: safe with either setting of LWIP_TCPIP_CORE_LOCKING.
        if (tcpip_callback_wait(copy_lwip_stats, &stats) == ERR_OK) {
            put(b, "# TYPE esp32_lwip_packets gauge\n# TYPE esp32_lwip_drops gauge\n# TYPE esp32_lwip_errors gauge\n");
#if IP_STATS
            put_lwip_proto(b, gw, "ip", stats.ip);
#endif
#if TCP_STATS
            put_lwip_proto(b, gw, "tcp", stats.tcp);
#endif
#if UDP_STATS
            put_lwip_proto(b, gw, "udp", stats.udp);
#endif
        }
    }
#endif
    feat_metrics_wifi_csi_stats_t csi_stats{};
    bool csi_available = false;
    bool csi_ready = false;
    std::uint32_t csi_frames = 0;
    float csi_amplitude = 0.0f, csi_motion = 0.0f;
    if (g_cfg.wifi_csi_stats_read != nullptr) {
        csi_available = g_cfg.wifi_csi_stats_read(&csi_stats);
        csi_ready = csi_available && csi_stats.ready;
        csi_frames = csi_available ? csi_stats.frames_total : 0;
        csi_amplitude = csi_available ? csi_stats.amplitude_mean : 0.0f;
        csi_motion = csi_available ? csi_stats.motion_score : 0.0f;
    } else if (g_cfg.wifi_csi_read != nullptr) {
        csi_available = g_cfg.wifi_csi_read(&csi_ready, &csi_frames, &csi_amplitude, &csi_motion);
    }
    if (g_cfg.wifi_csi_read != nullptr || g_cfg.wifi_csi_stats_read != nullptr) {
        put(b, "# TYPE esp32s3_wifi_csi_ready gauge\nesp32s3_wifi_csi_ready{gateway_id=\"%s\"} %u\n", gw,
            csi_available && csi_ready ? 1U : 0U);
        put(b, "# TYPE esp32s3_wifi_csi_frames_total counter\nesp32s3_wifi_csi_frames_total{gateway_id=\"%s\"} %lu\n", gw,
            csi_available ? static_cast<unsigned long>(csi_frames) : 0UL);
        put(b, "# TYPE esp32s3_wifi_csi_amplitude_mean gauge\nesp32s3_wifi_csi_amplitude_mean{gateway_id=\"%s\"} %.3f\n", gw,
            csi_available && csi_ready && std::isfinite(csi_amplitude) ? static_cast<double>(csi_amplitude) : 0.0);
        put(b, "# TYPE esp32s3_wifi_csi_motion_score gauge\nesp32s3_wifi_csi_motion_score{gateway_id=\"%s\"} %.3f\n", gw,
            csi_available && csi_ready && std::isfinite(csi_motion) ? static_cast<double>(csi_motion) : 0.0);
    }
    if (g_cfg.wifi_csi_stats_read != nullptr) {
        const feat_metrics_wifi_csi_stats_t &s = csi_stats;
        put(b, "# TYPE esp32s3_wifi_csi_motion_score_max gauge\n");
        put(b, "esp32s3_wifi_csi_motion_score_max{gateway_id=\"%s\"} %.3f\n", gw,
            csi_available && std::isfinite(s.motion_score_max) ? static_cast<double>(s.motion_score_max) : 0.0);
        put(b, "# TYPE esp32s3_wifi_csi_motion_score_stddev gauge\nesp32s3_wifi_csi_motion_score_stddev{gateway_id=\"%s\"} %.3f\n", gw,
            csi_available && std::isfinite(s.motion_score_stddev) ? static_cast<double>(s.motion_score_stddev) : 0.0);
        put(b, "# TYPE esp32s3_wifi_csi_amplitude_variance gauge\nesp32s3_wifi_csi_amplitude_variance{gateway_id=\"%s\"} %.3f\n", gw,
            csi_available && std::isfinite(s.amplitude_variance) ? static_cast<double>(s.amplitude_variance) : 0.0);
        put(b, "# TYPE esp32s3_wifi_csi_motion_peak_timestamp_seconds gauge\nesp32s3_wifi_csi_motion_peak_timestamp_seconds{gateway_id=\"%s\"} %.3f\n", gw,
            csi_available && std::isfinite(s.motion_peak_timestamp_seconds) ? s.motion_peak_timestamp_seconds : 0.0);
        put(b, "# TYPE esp32s3_wifi_csi_src_frames_total counter\n");
        for (std::size_t i = 0; csi_available && i < s.src_count && i < FEAT_METRICS_WIFI_CSI_MAX_KNOWN_MACS; ++i) {
            if (s.src_counts[i].frames == 0) continue;
            const std::uint8_t *m = s.src_counts[i].mac;
            put(b, "esp32s3_wifi_csi_src_frames_total{gateway_id=\"%s\",src_mac=\"%02x:%02x:%02x:%02x:%02x:%02x\"} %lu\n",
                gw, m[0], m[1], m[2], m[3], m[4], m[5], static_cast<unsigned long>(s.src_counts[i].frames));
        }
    }
}

esp_err_t host_metrics_handler(httpd_req_t *req) {
    if (!allowed(req)) return forbidden(req);
    const char *gw = g_gateway_id;
    wifi_ap_record_t ap{};
    const bool wifi_up = esp_wifi_sta_get_ap_info(&ap) == ESP_OK;
    static char storage[8192];  // Single host httpd worker serialises access; overflow detected by Buf.ok.
    Buf b{storage, sizeof(storage), 0, true};

    put(b, "# TYPE esp32s3_uptime_seconds gauge\nesp32s3_uptime_seconds{gateway_id=\"%s\"} %llu\n", gw,
        static_cast<unsigned long long>(uptime_seconds()));
    put(b, "# TYPE esp32s3_heap_free_bytes gauge\nesp32s3_heap_free_bytes{gateway_id=\"%s\"} %lu\n", gw,
        ul(esp_get_free_heap_size()));
    put(b, "# TYPE esp32s3_heap_min_free_bytes gauge\nesp32s3_heap_min_free_bytes{gateway_id=\"%s\"} %lu\n", gw,
        ul(esp_get_minimum_free_heap_size()));
    put(b, "# TYPE esp32s3_wifi_connected gauge\nesp32s3_wifi_connected{gateway_id=\"%s\"} %u\n", gw,
        wifi_up ? 1U : 0U);
    put(b, "# TYPE esp32s3_wifi_rssi_dbm gauge\nesp32s3_wifi_rssi_dbm{gateway_id=\"%s\"} %d\n", gw,
        wifi_up ? static_cast<int>(ap.rssi) : 0);
    if (g_cfg.tailscale_connected != nullptr) {
        put(b, "# TYPE esp32s3_tailscale_connected gauge\nesp32s3_tailscale_connected{gateway_id=\"%s\"} %u\n", gw,
            g_cfg.tailscale_connected() ? 1U : 0U);
    }
    if (g_cfg.mic_rms != nullptr) {
        char level[24] = "NaN";
        const double rms = g_cfg.mic_rms();
        if (std::isfinite(rms)) std::snprintf(level, sizeof(level), "%.6f", rms);
        put(b, "# TYPE xiao_sense_microphone_rms_ratio gauge\nxiao_sense_microphone_rms_ratio %s\n", level);
    }
    if (g_cfg.camera_ready != nullptr) {
        put(b, "# TYPE xiao_sense_camera_ready gauge\nxiao_sense_camera_ready %d\n", g_cfg.camera_ready() ? 1 : 0);
    }
    if (g_cfg.lora_ready != nullptr) {
        put(b, "# TYPE xiao_sense_lora_radio_ready gauge\nxiao_sense_lora_radio_ready %d\n",
            g_cfg.lora_ready() ? 1 : 0);
    }
    if (g_cfg.bme280_read != nullptr) {
        float t = NAN, h = NAN, p = NAN;
        if (g_cfg.bme280_read(&t, &h, &p)) {
            if (std::isfinite(t))
                put(b, "# TYPE esp32_temperature_celsius gauge\nesp32_temperature_celsius{gateway_id=\"%s\"} %.2f\n", gw,
                    static_cast<double>(t));
            if (std::isfinite(h))
                put(b, "# TYPE esp32_humidity_percent gauge\nesp32_humidity_percent{gateway_id=\"%s\"} %.2f\n", gw,
                    static_cast<double>(h));
            if (std::isfinite(p))
                put(b, "# TYPE esp32_pressure_hectopascals gauge\nesp32_pressure_hectopascals{gateway_id=\"%s\"} %.2f\n",
                    gw, static_cast<double>(p));
        }
    }
    if (g_cfg.bh1750_read != nullptr) {
        float lux = NAN;
        if (g_cfg.bh1750_read(&lux) && std::isfinite(lux))
            put(b, "# TYPE esp32_illuminance_lux gauge\nesp32_illuminance_lux{gateway_id=\"%s\"} %.2f\n", gw,
                static_cast<double>(lux));
    }
    if (g_cfg.chip_temp_read != nullptr) {
        float ct = NAN;
        if (g_cfg.chip_temp_read(&ct) && std::isfinite(ct))
            put(b, "# TYPE esp32_chip_temperature_celsius gauge\nesp32_chip_temperature_celsius{gateway_id=\"%s\"} %.2f\n",
                gw, static_cast<double>(ct));
    }
    low_load_metrics(b, gw, wifi_up, ap);
    // --- 8 memory / stack metrics ---
    put(b, "# TYPE esp32_internal_heap_free_bytes gauge\nesp32_internal_heap_free_bytes{gateway_id=\"%s\"} %lu\n", gw,
        ul(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)));
    put(b, "# TYPE esp32_internal_heap_min_free_bytes gauge\nesp32_internal_heap_min_free_bytes{gateway_id=\"%s\"} %lu\n",
        gw, ul(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)));
    put(b,
        "# TYPE esp32_internal_heap_largest_block_bytes gauge\nesp32_internal_heap_largest_block_bytes{gateway_id=\"%s\"} %lu\n",
        gw, ul(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)));
    put(b, "# TYPE esp32_psram_free_bytes gauge\nesp32_psram_free_bytes{gateway_id=\"%s\"} %lu\n", gw,
        ul(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
    put(b, "# TYPE esp32_psram_min_free_bytes gauge\nesp32_psram_min_free_bytes{gateway_id=\"%s\"} %lu\n", gw,
        ul(heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM)));
    put(b, "# TYPE esp32_psram_largest_block_bytes gauge\nesp32_psram_largest_block_bytes{gateway_id=\"%s\"} %lu\n", gw,
        ul(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM)));
    put(b, "# TYPE esp32_dma_heap_free_bytes gauge\nesp32_dma_heap_free_bytes{gateway_id=\"%s\"} %lu\n", gw,
        ul(heap_caps_get_free_size(MALLOC_CAP_DMA)));
    put(b, "# TYPE esp32_task_stack_high_water_mark_bytes gauge\n");
    for (std::size_t i = 0; i < g_cfg.task_count && i < FEAT_METRICS_MAX_TASKS; ++i) {
        const TaskHandle_t h = g_cfg.tasks[i].get != nullptr ? g_cfg.tasks[i].get() : nullptr;
        if (h == nullptr) continue;
        put(b, "esp32_task_stack_high_water_mark_bytes{gateway_id=\"%s\",task=\"%s\"} %lu\n", gw, g_cfg.tasks[i].name,
            static_cast<unsigned long>(uxTaskGetStackHighWaterMark(h)) * sizeof(StackType_t));
    }
    {
        const unsigned long hwm =
            static_cast<unsigned long>(uxTaskGetStackHighWaterMark(xTaskGetCurrentTaskHandle())) * sizeof(StackType_t);
        put(b, "esp32_task_stack_high_water_mark_bytes{gateway_id=\"%s\",task=\"httpd_80\"} %lu\n", gw, hwm);
    }
    if (!b.ok) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "metrics buffer overflow");
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, "text/plain; version=0.0.4; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, storage, static_cast<ssize_t>(b.n));
}

esp_err_t snapshot_gate(httpd_req_t *req) {
    if (!allowed(req)) return forbidden(req);
    return g_cfg.snapshot_handler(req);
}

esp_err_t lora_gate(httpd_req_t *req) {
    if (!allowed(req)) return forbidden(req);
    return g_cfg.lora_metrics_handler(req);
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
    metrics.handler = host_side ? host_metrics_handler : lora_gate;
    httpd_register_uri_handler(h, &metrics);
    if (host_side && g_cfg.snapshot_handler != nullptr) {
        httpd_uri_t snap{};
        snap.uri = "/snapshot.jpg";
        snap.method = HTTP_GET;
        snap.handler = snapshot_gate;
        httpd_register_uri_handler(h, &snap);
    }
    ESP_LOGI(TAG, "HTTP server on :%u (access control=%d)", port, g_cfg.access_check != nullptr ? 1 : 0);
    return h;
}
}  // namespace

const char *feat_metrics_httpd_gateway_id() {
    if (g_gateway_id[0] == '\0') {
        std::uint8_t mac[6]{};
        esp_read_mac(mac, ESP_MAC_WIFI_STA);
        std::snprintf(g_gateway_id, sizeof(g_gateway_id), "esp32s3-%02x%02x%02x%02x%02x%02x", mac[0], mac[1], mac[2],
                      mac[3], mac[4], mac[5]);
    }
    return g_gateway_id;
}

feat_metrics_httpd_config_t feat_metrics_httpd_config_defaults() {
    feat_metrics_httpd_config_t cfg{};
    cfg.enable_heap_total = true;
    cfg.enable_reset_reason = true;
    cfg.enable_cpu_freq = true;
    cfg.enable_tasks_count = true;
    cfg.enable_nvs_stats = true;
    cfg.enable_build_info = true;
    cfg.enable_wifi_detail = true;
    cfg.enable_lwip_stats = false;
    return cfg;
}

bool feat_metrics_httpd_start(const feat_metrics_httpd_config_t *cfg) {
    if (cfg == nullptr) return false;
    g_cfg = *cfg;
    feat_metrics_httpd_gateway_id();
    const std::uint16_t host_port = cfg->host_port != 0 ? cfg->host_port : 80;
    const std::uint16_t lora_port = cfg->lora_port != 0 ? cfg->lora_port : 9102;
    bool ok = start_server(host_port, 32768, true) != nullptr;
    if (cfg->lora_metrics_handler != nullptr) ok = (start_server(lora_port, 32769, false) != nullptr) && ok;
    return ok;
}
