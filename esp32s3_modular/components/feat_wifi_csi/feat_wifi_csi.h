#ifndef FEAT_WIFI_CSI_H
#define FEAT_WIFI_CSI_H

#include <cstddef>
#include <cstdint>

constexpr std::size_t FEAT_WIFI_CSI_MAX_KNOWN_MACS = 8;

struct feat_wifi_csi_src_count_t {
    std::uint8_t mac[6];
    std::uint32_t frames;
};

struct feat_wifi_csi_stats_t {
    bool ready;
    std::uint32_t frames_total;
    float amplitude_mean;
    float motion_score;
    float motion_score_max;
    float motion_score_stddev;
    float amplitude_variance;
    double motion_peak_timestamp_seconds;
    feat_wifi_csi_src_count_t src_counts[FEAT_WIFI_CSI_MAX_KNOWN_MACS];
    std::size_t src_count;
};

// Call from app_main AFTER Wi-Fi start; no promiscuous mode, probes, or injected traffic.
// Returns false if CONFIG_ESP_WIFI_CSI_ENABLED is off, Wi-Fi is stopped, or setup fails.
// Owns the driver's single CSI callback; repeat successful calls are idempotent.
bool feat_wifi_csi_start();
// Task-context snapshot, compatible with feat_metrics_httpd_config_t::wifi_csi_read.
// All outputs are optional and cleared on false (disabled/not started).
// ready means at least one amplitude sample was collected; frames_total counts all valid
// received CSI frames, while amplitude/motion are updated at most once per 50 ms.
// Amplitude is mean I/Q magnitude in driver units; motion is EMA(abs(delta)), alpha=1/8.
bool feat_wifi_csi_read(bool *ready, std::uint32_t *frames_total, float *amplitude_mean, float *motion_score);
void feat_wifi_csi_set_known_macs(const std::uint8_t (*macs)[6], std::size_t count);
bool feat_wifi_csi_read_stats(feat_wifi_csi_stats_t *out);

#endif
