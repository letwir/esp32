#include "feat_sense_mic.h"

#include <cmath>
#include <cstdint>

#include "driver/i2s_pdm.h"
#include "esp_log.h"

namespace {
const char *TAG = "sense_mic";
volatile bool g_ready = false;
volatile double g_rms = NAN;
TaskHandle_t g_task = nullptr;  // published only after I2S init succeeded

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
    g_task = xTaskGetCurrentTaskHandle();
    g_ready = true;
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
            g_rms = std::sqrt(static_cast<double>(count * sq - sum * sum)) / (count * 32768.0);
        } else {
            g_rms = NAN;
        }
        vTaskDelay(pdMS_TO_TICKS(250));
    }
}
}  // namespace

bool feat_sense_mic_start() { return xTaskCreate(mic_task, "pdm_mic", 4096, nullptr, 3, nullptr) == pdPASS; }
bool feat_sense_mic_ready() { return g_ready; }
double feat_sense_mic_rms() { return g_rms; }
TaskHandle_t feat_sense_mic_task() { return g_task; }
