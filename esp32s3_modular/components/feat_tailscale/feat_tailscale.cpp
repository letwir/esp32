#include "feat_tailscale.h"

#include <arpa/inet.h>
#include <sys/socket.h>

#include <cstring>

#include "esp_log.h"

extern "C" {
#include "microlink.h"
}

namespace {
const char *TAG = "tailscale";
microlink_t *g_ml = nullptr;
bool g_started = false;
bool g_vpn_was_connected = false;
bool g_login_printed = false;
char g_hostname[64] = "esp32s3";
char g_auth_key[256] = "";  // never logged
char g_peer_ip[40] = "";

void copy_str(char *dst, std::size_t cap, const char *src) {
    if (src == nullptr) {
        dst[0] = '\0';
        return;
    }
    std::strncpy(dst, src, cap - 1);
    dst[cap - 1] = '\0';
}

void start_once() {
    if (g_started) return;
    microlink_config_t cfg{};
    cfg.device_name = g_hostname;
    if (g_auth_key[0] != '\0') cfg.auth_key = g_auth_key;
    if (g_peer_ip[0] != '\0') {
        const std::uint32_t peer = microlink_parse_ip(g_peer_ip);
        if (peer != 0) cfg.priority_peer_ip = peer;
        else ESP_LOGW(TAG, "priority peer IP is not a valid IPv4 address");
    }
    g_ml = microlink_init(&cfg);
    if (g_ml == nullptr) {
        ESP_LOGE(TAG, "microlink_init failed");
        return;
    }
    if (microlink_start(g_ml) != ESP_OK) {
        ESP_LOGE(TAG, "microlink_start failed");
        return;
    }
    g_started = true;
    ESP_LOGI(TAG, "MicroLink started as '%s'", g_hostname);
}
}  // namespace

bool feat_tailscale_init(const feat_tailscale_config_t *cfg) {
    if (cfg == nullptr) return false;
    if (cfg->hostname != nullptr && cfg->hostname[0] != '\0') copy_str(g_hostname, sizeof(g_hostname), cfg->hostname);
    copy_str(g_auth_key, sizeof(g_auth_key), cfg->auth_key);
    copy_str(g_peer_ip, sizeof(g_peer_ip), cfg->priority_peer_ip);
    return true;
}

void feat_tailscale_on_wifi_up(bool reconnect) {
    if (!reconnect || !g_started) {
        start_once();
    } else if (g_ml != nullptr) {
        microlink_rebind(g_ml);  // new uplink: rebind sockets/endpoints
        ESP_LOGI(TAG, "MicroLink rebound after Wi-Fi reconnect");
    }
    g_login_printed = false;
}

void feat_tailscale_poll() {
    if (g_ml == nullptr) return;
    const bool connected = microlink_is_connected(g_ml);
    if (connected && !g_vpn_was_connected) {
        char ip_str[16]{};
        microlink_ip_to_str(microlink_get_vpn_ip(g_ml), ip_str);
        ESP_LOGI(TAG, "Tailscale VPN connected, IP: %s", ip_str);
    }
    g_vpn_was_connected = connected;
    if (g_auth_key[0] == '\0' && !g_login_printed && !connected) {
        char url[MICROLINK_AUTH_URL_MAX];
        if (microlink_get_auth_url(g_ml, url, sizeof(url)) == ESP_OK && url[0] != '\0') {
            ESP_LOGI(TAG, "Tailscale login required, open: %s", url);
            g_login_printed = true;
        }
    }
}

bool feat_tailscale_connected() { return g_ml != nullptr && microlink_is_connected(g_ml); }

std::uint32_t feat_tailscale_vpn_ip() { return feat_tailscale_connected() ? microlink_get_vpn_ip(g_ml) : 0; }

bool feat_tailscale_http_allowed(httpd_req_t *req, bool allow_lan) {
    if (allow_lan) return true;
    if (g_ml == nullptr || !microlink_is_connected(g_ml)) return false;
    const std::uint32_t vpn = microlink_get_vpn_ip(g_ml);  // host byte order
    if (vpn == 0) return false;
    const int fd = httpd_req_to_sockfd(req);
    if (fd < 0) return false;
    sockaddr_storage ss{};
    socklen_t len = sizeof(ss);
    if (getsockname(fd, reinterpret_cast<sockaddr *>(&ss), &len) != 0) return false;
    std::uint32_t local = 0;
    if (ss.ss_family == AF_INET) {
        local = ntohl(reinterpret_cast<sockaddr_in *>(&ss)->sin_addr.s_addr);
    } else if (ss.ss_family == AF_INET6) {
        const in6_addr &a = reinterpret_cast<sockaddr_in6 *>(&ss)->sin6_addr;
        static const std::uint8_t prefix[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF};
        if (std::memcmp(a.s6_addr, prefix, sizeof(prefix)) != 0) return false;  // not IPv4-mapped
        std::uint32_t be;
        std::memcpy(&be, a.s6_addr + 12, 4);
        local = ntohl(be);
    } else {
        return false;
    }
    return local == vpn;
}

bool feat_tailscale_http_tailnet_only(httpd_req_t *req) { return feat_tailscale_http_allowed(req, false); }

esp_err_t feat_tailscale_send_forbidden(httpd_req_t *req) {
    httpd_resp_set_status(req, "403 Forbidden");
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_sendstr(req, "403 Forbidden: Tailnet access only\n");
}
