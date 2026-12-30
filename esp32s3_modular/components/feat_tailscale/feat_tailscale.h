#ifndef FEAT_TAILSCALE_H
#define FEAT_TAILSCALE_H
// MicroLink (camm2325/microlink v2.3.0) Tailscale glue + Tailnet-only HTTP guard.
#include <cstdint>

#include "esp_err.h"
#include "esp_http_server.h"

struct feat_tailscale_config_t {
    const char *hostname;          // device name on the tailnet
    const char *auth_key;          // empty/null => interactive login URL is logged (key never logged)
    const char *priority_peer_ip;  // optional tailnet IPv4 to prioritise, may be empty/null
};

// Stores the configuration (strings are copied). Does not touch the network.
bool feat_tailscale_init(const feat_tailscale_config_t *cfg);
// Call from the Wi-Fi "got IP" hook: first call starts MicroLink, later calls rebind.
void feat_tailscale_on_wifi_up(bool reconnect);
// Call periodically while Wi-Fi is up: logs the VPN IP once per connect and the login URL if needed.
void feat_tailscale_poll();
bool feat_tailscale_connected();
std::uint32_t feat_tailscale_vpn_ip();  // host byte order, 0 when not connected

// True when allow_lan, or when the request arrived on our Tailscale IPv4 (getsockname based).
bool feat_tailscale_http_allowed(httpd_req_t *req, bool allow_lan);
// Convenience for feat_metrics_httpd access_check: strictly Tailnet-only.
bool feat_tailscale_http_tailnet_only(httpd_req_t *req);
// Sends "403 Forbidden: Tailnet access only".
esp_err_t feat_tailscale_send_forbidden(httpd_req_t *req);

#endif
