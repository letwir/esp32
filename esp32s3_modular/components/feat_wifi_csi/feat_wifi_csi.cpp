#include "feat_wifi_csi.h"

#include "sdkconfig.h"

#if CONFIG_ESP_WIFI_CSI_ENABLED
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"

namespace {
const char *TAG = "wifi_csi";
constexpr std::int64_t SAMPLE_INTERVAL_US = 50000;
// Bound callback work even for an unexpectedly long driver buffer.
constexpr unsigned MAX_CSI_BYTES = 1024;
portMUX_TYPE g_lock = portMUX_INITIALIZER_UNLOCKED;
bool g_started = false;
bool g_ready = false;
std::uint32_t g_frames = 0;
std::int64_t g_last_sample_us = -SAMPLE_INTERVAL_US;
std::uint32_t g_amplitude_q8 = 0;
std::uint32_t g_motion_q8 = 0;

// Integer square root keeps the callback/critical sections free of floating point.
std::uint32_t isqrt(std::uint32_t value) {
    std::uint32_t root = 0;
    for (std::uint32_t bit = 1U << 30; bit != 0; bit >>= 2) {
        if (value >= root + bit) {
            value -= root + bit;
            root = (root >> 1) + bit;
        } else {
            root >>= 1;
        }
    }
    return root;
}

void csi_rx(void *, wifi_csi_info_t *info) {
    if (info == nullptr || info->buf == nullptr) return;
    const unsigned begin = info->first_word_invalid ? 4U : 0U;
    const unsigned end = info->len < MAX_CSI_BYTES ? info->len : MAX_CSI_BYTES;
    if (end < begin + 2) return;
    const std::int64_t now = esp_timer_get_time();
    // ISR-safe spinlock primitives also work in the IDF Wi-Fi task callback.
    portENTER_CRITICAL_ISR(&g_lock);
    ++g_frames;
    const bool sample = now - g_last_sample_us >= SAMPLE_INTERVAL_US;
    if (sample) g_last_sample_us = now;
    portEXIT_CRITICAL_ISR(&g_lock);
    if (!sample) return;

    std::uint32_t sum_q8 = 0;
    unsigned pairs = 0;
    for (unsigned i = begin; i + 1 < end; i += 2) {
        const int im = info->buf[i];
        const int re = info->buf[i + 1];
        sum_q8 += isqrt(static_cast<std::uint32_t>(im * im + re * re) << 16);
        ++pairs;
    }
    const std::uint32_t mean_q8 = sum_q8 / pairs;
    portENTER_CRITICAL_ISR(&g_lock);
    if (g_ready) {
        const std::uint32_t delta = mean_q8 > g_amplitude_q8 ? mean_q8 - g_amplitude_q8
                                                                    : g_amplitude_q8 - mean_q8;
        g_motion_q8 = (7 * g_motion_q8 + delta) / 8;
    }
    g_amplitude_q8 = mean_q8;
    g_ready = true;
    portEXIT_CRITICAL_ISR(&g_lock);
}
}  // namespace
#endif

bool feat_wifi_csi_start() {
#if CONFIG_ESP_WIFI_CSI_ENABLED
    std::int8_t power = 0;
    if (esp_wifi_get_max_tx_power(&power) != ESP_OK) return false;
    if (g_started) return true;
    wifi_csi_config_t cfg{};
    cfg.lltf_en = true;
    cfg.htltf_en = true;
    cfg.stbc_htltf2_en = true;
    cfg.ltf_merge_en = true;
    cfg.channel_filter_en = true;
    esp_err_t err = esp_wifi_set_csi_config(&cfg);
    if (err == ESP_OK) err = esp_wifi_set_csi_rx_cb(csi_rx, nullptr);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "CSI setup failed: %s", esp_err_to_name(err));
        return false;
    }
    err = esp_wifi_set_csi(true);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "CSI enable failed: %s", esp_err_to_name(err));
        const esp_err_t cleanup = esp_wifi_set_csi_rx_cb(nullptr, nullptr);
        if (cleanup != ESP_OK) ESP_LOGW(TAG, "CSI callback cleanup failed: %s", esp_err_to_name(cleanup));
        return false;
    }
    g_started = true;
    return true;
#else
    return false;
#endif
}

bool feat_wifi_csi_read(bool *ready, std::uint32_t *frames_total, float *amplitude_mean, float *motion_score) {
    if (ready != nullptr) *ready = false;
    if (frames_total != nullptr) *frames_total = 0;
    if (amplitude_mean != nullptr) *amplitude_mean = 0;
    if (motion_score != nullptr) *motion_score = 0;
#if CONFIG_ESP_WIFI_CSI_ENABLED
    std::int8_t power = 0;
    if (!g_started || esp_wifi_get_max_tx_power(&power) != ESP_OK) return false;
    portENTER_CRITICAL(&g_lock);
    const bool have_sample = g_ready;
    const std::uint32_t frames = g_frames;
    const std::uint32_t amplitude = g_amplitude_q8;
    const std::uint32_t motion = g_motion_q8;
    portEXIT_CRITICAL(&g_lock);
    if (ready != nullptr) *ready = have_sample;
    if (frames_total != nullptr) *frames_total = frames;
    if (amplitude_mean != nullptr) *amplitude_mean = static_cast<float>(amplitude) / 256.0f;
    if (motion_score != nullptr) *motion_score = static_cast<float>(motion) / 256.0f;
    return true;
#else
    return false;
#endif
}
