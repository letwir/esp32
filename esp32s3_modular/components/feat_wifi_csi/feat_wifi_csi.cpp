#include "feat_wifi_csi.h"

#include "sdkconfig.h"

#if CONFIG_ESP_WIFI_CSI_ENABLED
#include <cmath>
#include <cstring>
#include <sys/time.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#endif

namespace {
const char *TAG = "wifi_csi";
constexpr std::int64_t SAMPLE_INTERVAL_US = 50000;
constexpr std::int64_t WINDOW_US = 10000000;
constexpr unsigned MAX_CSI_BYTES = 1024;
constexpr std::size_t SAMPLE_RING_SIZE = 256;
portMUX_TYPE g_lock = portMUX_INITIALIZER_UNLOCKED;
bool g_started = false;
bool g_ready = false;
std::uint32_t g_frames = 0;
std::int64_t g_last_sample_us = -SAMPLE_INTERVAL_US;
std::uint32_t g_amplitude_q8 = 0;
std::uint32_t g_motion_q8 = 0;
struct Sample { std::int64_t mono_us; std::uint32_t amp_q8; std::uint32_t motion_q8; };
Sample g_samples[SAMPLE_RING_SIZE]{};
std::size_t g_sample_next = 0;
std::size_t g_sample_count = 0;
feat_wifi_csi_src_count_t g_src_counts[FEAT_WIFI_CSI_MAX_KNOWN_MACS]{};
std::size_t g_src_count = 0;

std::uint32_t isqrt(std::uint32_t value) {
    std::uint32_t root = 0;
    for (std::uint32_t bit = 1U << 30; bit != 0; bit >>= 2) {
        if (value >= root + bit) { value -= root + bit; root = (root >> 1) + bit; }
        else root >>= 1;
    }
    return root;
}

void csi_rx(void *, wifi_csi_info_t *info) {
    if (info == nullptr || info->buf == nullptr) return;
    const unsigned begin = info->first_word_invalid ? 4U : 0U;
    const unsigned end = info->len < MAX_CSI_BYTES ? info->len : MAX_CSI_BYTES;
    if (end < begin + 2) return;
    const std::int64_t now = esp_timer_get_time();
    portENTER_CRITICAL_ISR(&g_lock);
    ++g_frames;
    for (std::size_t i = 0; i < g_src_count; ++i) {
        bool equal = true;
        for (unsigned j = 0; j < 6; ++j) equal = equal && g_src_counts[i].mac[j] == info->mac[j];
        if (equal) { ++g_src_counts[i].frames; break; }
    }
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
        const std::uint32_t delta = mean_q8 > g_amplitude_q8 ? mean_q8 - g_amplitude_q8 : g_amplitude_q8 - mean_q8;
        g_motion_q8 = (7 * g_motion_q8 + delta) / 8;
    }
    g_amplitude_q8 = mean_q8;
    g_ready = true;
    g_samples[g_sample_next] = {now, mean_q8, g_motion_q8};
    g_sample_next = (g_sample_next + 1) % SAMPLE_RING_SIZE;
    if (g_sample_count < SAMPLE_RING_SIZE) ++g_sample_count;
    portEXIT_CRITICAL_ISR(&g_lock);
}
}  // namespace

bool feat_wifi_csi_start() {
#if CONFIG_ESP_WIFI_CSI_ENABLED
    std::int8_t power = 0;
    if (esp_wifi_get_max_tx_power(&power) != ESP_OK) return false;
    if (g_started) return true;
    wifi_csi_config_t cfg{};
    cfg.lltf_en = true; cfg.htltf_en = true; cfg.stbc_htltf2_en = true;
    cfg.ltf_merge_en = true; cfg.channel_filter_en = true;
    esp_err_t err = esp_wifi_set_csi_config(&cfg);
    if (err == ESP_OK) err = esp_wifi_set_csi_rx_cb(csi_rx, nullptr);
    if (err != ESP_OK) { ESP_LOGW(TAG, "CSI setup failed: %s", esp_err_to_name(err)); return false; }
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

void feat_wifi_csi_set_known_macs(const std::uint8_t (*macs)[6], std::size_t count) {
#if CONFIG_ESP_WIFI_CSI_ENABLED
    if (count > FEAT_WIFI_CSI_MAX_KNOWN_MACS) count = FEAT_WIFI_CSI_MAX_KNOWN_MACS;
    portENTER_CRITICAL(&g_lock);
    feat_wifi_csi_src_count_t updated[FEAT_WIFI_CSI_MAX_KNOWN_MACS]{};
    std::size_t used = 0;
    if (macs != nullptr) {
        for (std::size_t i = 0; i < count; ++i) {
            bool duplicate = false;
            for (std::size_t k = 0; k < used; ++k) duplicate = duplicate || std::memcmp(updated[k].mac, macs[i], 6) == 0;
            if (duplicate) continue;
            std::memcpy(updated[used].mac, macs[i], 6);
            for (std::size_t old = 0; old < g_src_count; ++old)
                if (std::memcmp(g_src_counts[old].mac, macs[i], 6) == 0) updated[used].frames = g_src_counts[old].frames;
            ++used;
        }
    }
    std::memcpy(g_src_counts, updated, sizeof(updated));
    g_src_count = used;
    portEXIT_CRITICAL(&g_lock);
#else
    (void)macs; (void)count;
#endif
}

bool feat_wifi_csi_read_stats(feat_wifi_csi_stats_t *out) {
    if (out == nullptr) return false;
    *out = {};
#if CONFIG_ESP_WIFI_CSI_ENABLED
    if (!g_started) return false;
    std::int8_t power = 0;
    if (esp_wifi_get_max_tx_power(&power) != ESP_OK) return false;
    wifi_ap_record_t ap{};
    const bool have_ap = esp_wifi_sta_get_ap_info(&ap) == ESP_OK;
    if (have_ap) {
        std::uint8_t known[FEAT_WIFI_CSI_MAX_KNOWN_MACS][6]{};
        std::size_t n = 1;
        std::memcpy(known[0], ap.bssid, 6);
        portENTER_CRITICAL(&g_lock);
        for (std::size_t i = 0; i < g_src_count && n < FEAT_WIFI_CSI_MAX_KNOWN_MACS; ++i) {
            if (std::memcmp(g_src_counts[i].mac, ap.bssid, 6) == 0) continue;
            std::memcpy(known[n++], g_src_counts[i].mac, 6);
        }
        portEXIT_CRITICAL(&g_lock);
        feat_wifi_csi_set_known_macs(known, n);
    }
    Sample samples[SAMPLE_RING_SIZE]{};
    std::size_t count = 0;
    portENTER_CRITICAL(&g_lock);
    out->ready = g_ready;
    out->frames_total = g_frames;
    out->amplitude_mean = static_cast<float>(g_amplitude_q8) / 256.0f;
    out->motion_score = static_cast<float>(g_motion_q8) / 256.0f;
    out->src_count = g_src_count;
    std::memcpy(out->src_counts, g_src_counts, sizeof(g_src_counts));
    count = g_sample_count;
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t index = (g_sample_next + SAMPLE_RING_SIZE - count + i) % SAMPLE_RING_SIZE;
        samples[i] = g_samples[index];
    }
    portEXIT_CRITICAL(&g_lock);
    const std::int64_t now = esp_timer_get_time();
    double motion_sum = 0.0, motion_sq_sum = 0.0, amp_sum = 0.0, amp_sq_sum = 0.0;
    std::size_t valid = 0;
    std::int64_t peak_us = 0;
    std::uint32_t peak = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const Sample &s = samples[i];
        if (s.mono_us > now || now - s.mono_us > WINDOW_US) continue;
        const double m = static_cast<double>(s.motion_q8) / 256.0;
        const double a = static_cast<double>(s.amp_q8) / 256.0;
        motion_sum += m; motion_sq_sum += m * m; amp_sum += a; amp_sq_sum += a * a;
        if (valid == 0 || s.motion_q8 > peak) { peak = s.motion_q8; peak_us = s.mono_us; }
        ++valid;
    }
    if (valid != 0) {
        const double n = static_cast<double>(valid);
        const double motion_mean = motion_sum / n;
        const double amp_mean = amp_sum / n;
        out->motion_score_max = static_cast<float>(peak) / 256.0f;
        out->motion_score_stddev = static_cast<float>(std::sqrt(std::max(0.0, motion_sq_sum / n - motion_mean * motion_mean)));
        out->amplitude_variance = static_cast<float>(std::max(0.0, amp_sq_sum / n - amp_mean * amp_mean));
        timeval tv{};
        if (gettimeofday(&tv, nullptr) == 0 && tv.tv_sec > 1700000000) {
            const double wall_now = static_cast<double>(tv.tv_sec) + static_cast<double>(tv.tv_usec) / 1000000.0;
            out->motion_peak_timestamp_seconds = wall_now - static_cast<double>(now - peak_us) / 1000000.0;
        }
    }
    return true;
#else
    return false;
#endif
}
