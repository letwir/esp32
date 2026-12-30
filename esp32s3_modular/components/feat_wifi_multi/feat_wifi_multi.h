#ifndef FEAT_WIFI_MULTI_H
#define FEAT_WIFI_MULTI_H
// 3-SSID round-robin Wi-Fi STA + SNTP. Passwords are never logged.
#include <cstdint>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Called every time the STA obtains an IP. reconnect=false on the first one.
typedef void (*feat_wifi_ip_cb_t)(bool reconnect, void *ctx);
// Called about every 2 s while associated (hook for VPN / login polling).
typedef void (*feat_wifi_tick_cb_t)(void *ctx);

struct feat_wifi_multi_config_t {
    const char *ssid[3];      // empty / null slots are skipped (strings are copied)
    const char *password[3];
    const char *ntp_server;   // null => "pool.ntp.org"
    feat_wifi_ip_cb_t on_got_ip;
    feat_wifi_tick_cb_t on_tick;
    void *cb_ctx;
};

// Initialises netif/event loop/Wi-Fi and starts the round-robin task.
bool feat_wifi_multi_start(const feat_wifi_multi_config_t *cfg);
// Task handle of the round-robin task (nullptr until started).
TaskHandle_t feat_wifi_multi_task();
// True when associated; *rssi_dbm (optional) receives the AP RSSI.
bool feat_wifi_multi_connected(int *rssi_dbm);
// Number of WIFI_EVENT_STA_DISCONNECTED events since boot (including deliberate reconnects).
std::uint32_t feat_wifi_multi_disconnect_count();

#endif
