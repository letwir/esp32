#include "feat_wifi_multi.h"

#include <atomic>
#include <cstring>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_sntp.h"
#include "esp_wifi.h"
#include "freertos/event_groups.h"

namespace {
const char *TAG = "wifi_multi";
constexpr std::uint32_t WIFI_ATTEMPT_MS = 20000;
constexpr int BIT_GOT_IP = BIT0;
constexpr int BIT_LOST = BIT1;

struct Slot {
    char ssid[33];
    char pass[65];
};

EventGroupHandle_t g_events = nullptr;
TaskHandle_t g_task = nullptr;
Slot g_slots[3];
int g_slot_count = 0;
char g_ntp[64] = "pool.ntp.org";
feat_wifi_ip_cb_t g_on_ip = nullptr;
feat_wifi_tick_cb_t g_on_tick = nullptr;
void *g_cb_ctx = nullptr;
volatile bool g_sntp_started = false;
std::atomic<std::uint32_t> g_disconnects{0};

void event_handler(void *, esp_event_base_t base, std::int32_t id, void *data) {
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        g_disconnects.fetch_add(1, std::memory_order_relaxed);
        xEventGroupClearBits(g_events, BIT_GOT_IP);
        xEventGroupSetBits(g_events, BIT_LOST);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const auto *ev = static_cast<const ip_event_got_ip_t *>(data);
        if (ev != nullptr) ESP_LOGI(TAG, "Wi-Fi LAN IP: " IPSTR, IP2STR(&ev->ip_info.ip));
        xEventGroupClearBits(g_events, BIT_LOST);
        xEventGroupSetBits(g_events, BIT_GOT_IP);
    }
}

void add_slot(const char *ssid, const char *pass) {
    if (ssid == nullptr || ssid[0] == '\0' || g_slot_count >= 3) return;
    Slot &s = g_slots[g_slot_count++];
    std::strncpy(s.ssid, ssid, sizeof(s.ssid) - 1);
    s.ssid[sizeof(s.ssid) - 1] = '\0';
    std::strncpy(s.pass, pass != nullptr ? pass : "", sizeof(s.pass) - 1);
    s.pass[sizeof(s.pass) - 1] = '\0';
}

void start_sntp_once() {
    if (g_sntp_started) return;
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, g_ntp);
    esp_sntp_init();
    g_sntp_started = true;
}

void wifi_task(void *) {
    int slot = 0;
    bool had_ip = false;
    for (;;) {
        if (g_slot_count == 0) {
            ESP_LOGW(TAG, "No Wi-Fi SSID configured (see secrets.example.h)");
            vTaskDelay(pdMS_TO_TICKS(30000));
            continue;
        }
        const Slot &s = g_slots[slot];
        wifi_config_t wc{};
        std::strncpy(reinterpret_cast<char *>(wc.sta.ssid), s.ssid, sizeof(wc.sta.ssid) - 1);
        std::strncpy(reinterpret_cast<char *>(wc.sta.password), s.pass, sizeof(wc.sta.password) - 1);
        wc.sta.threshold.authmode = s.pass[0] != '\0' ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
        wc.sta.pmf_cfg.capable = true;
        wc.sta.pmf_cfg.required = false;
        wc.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
        ESP_LOGI(TAG, "Wi-Fi: trying slot %d (SSID '%s')", slot + 1, s.ssid);  // password never logged
        esp_wifi_disconnect();
        xEventGroupClearBits(g_events, BIT_GOT_IP | BIT_LOST);
        esp_wifi_set_config(WIFI_IF_STA, &wc);
        esp_wifi_connect();
        const EventBits_t bits =
            xEventGroupWaitBits(g_events, BIT_GOT_IP, pdFALSE, pdFALSE, pdMS_TO_TICKS(WIFI_ATTEMPT_MS));
        if ((bits & BIT_GOT_IP) == 0) {
            slot = (slot + 1) % g_slot_count;
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        ESP_LOGI(TAG, "Wi-Fi connected on slot %d", slot + 1);
        start_sntp_once();
        if (g_on_ip != nullptr) g_on_ip(had_ip, g_cb_ctx);
        had_ip = true;
        for (;;) {
            const EventBits_t lost =
                xEventGroupWaitBits(g_events, BIT_LOST, pdFALSE, pdFALSE, pdMS_TO_TICKS(2000));
            if (lost & BIT_LOST) break;
            if (g_on_tick != nullptr) g_on_tick(g_cb_ctx);
        }
        ESP_LOGW(TAG, "Wi-Fi lost; moving to next slot");
        slot = (slot + 1) % g_slot_count;
    }
}
}  // namespace

bool feat_wifi_multi_start(const feat_wifi_multi_config_t *cfg) {
    if (cfg == nullptr || g_events != nullptr) return false;
    for (int i = 0; i < 3; ++i) add_slot(cfg->ssid[i], cfg->password[i]);
    if (cfg->ntp_server != nullptr && cfg->ntp_server[0] != '\0') {
        std::strncpy(g_ntp, cfg->ntp_server, sizeof(g_ntp) - 1);
        g_ntp[sizeof(g_ntp) - 1] = '\0';
    }
    g_on_ip = cfg->on_got_ip;
    g_on_tick = cfg->on_tick;
    g_cb_ctx = cfg->cb_ctx;

    g_events = xEventGroupCreate();
    if (g_events == nullptr) return false;
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, event_handler, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, event_handler, nullptr));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    if (xTaskCreate(wifi_task, "wifi_rr", 6144, nullptr, 5, &g_task) != pdPASS) {
        g_task = nullptr;
        return false;
    }
    return true;
}

TaskHandle_t feat_wifi_multi_task() { return g_task; }

std::uint32_t feat_wifi_multi_disconnect_count() { return g_disconnects.load(std::memory_order_relaxed); }

bool feat_wifi_multi_connected(int *rssi_dbm) {
    wifi_ap_record_t ap{};
    const bool up = esp_wifi_sta_get_ap_info(&ap) == ESP_OK;
    if (rssi_dbm != nullptr) *rssi_dbm = up ? static_cast<int>(ap.rssi) : 0;
    return up;
}
