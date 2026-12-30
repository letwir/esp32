#ifndef FEAT_WIFI_CSI_H
#define FEAT_WIFI_CSI_H

#include <cstdint>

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

#endif
