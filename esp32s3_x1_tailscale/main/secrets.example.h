#ifndef X1_SECRETS_H
#define X1_SECRETS_H
#include <cstddef>
#include <cstdint>
// Copy to main/secrets.h (git-ignored) and fill locally. NEVER commit real
// credentials. Empty Wi-Fi slots are skipped by the round-robin connector.
#define WIFI_SSID_1 ""
#define WIFI_PASSWORD_1 ""
#define WIFI_SSID_2 ""
#define WIFI_PASSWORD_2 ""
#define WIFI_SSID_3 ""
#define WIFI_PASSWORD_3 ""

// Tailscale pre-auth key. Empty => interactive login URL is printed instead.
#define TAILSCALE_AUTH_KEY ""
#define TAILSCALE_HOSTNAME "xiao-esp32s3-sense"
// Optional tailnet IPv4 (e.g. your Prometheus host) MicroLink should prioritise.
#define TAILSCALE_PRIORITY_PEER_IP ""

constexpr char NTP_SERVER[] = "pool.ntp.org";
// Public Meshtastic default shorthand, NOT a private key. Replace locally with
// exactly 16 or 32 raw bytes to receive an authorized private channel.
constexpr std::uint8_t LORA_PSK[] = {0x01};
constexpr char LORA_CHANNEL_NAME[] = "LongFast";

// 0: HTTP (:80 and :9102) answers only requests that arrive on the Tailnet IP.
// 1: also answer on the LAN address (not recommended).
#define ALLOW_LAN_HTTP 0
#define EXPORT_POSITION 1

// Empty allowlist permits up to 16 distinct nodes.
constexpr std::uint32_t ALLOWED_NODE_IDS[] = {0};
constexpr std::size_t ALLOWED_NODE_COUNT = 0;
static_assert(ALLOWED_NODE_COUNT <= sizeof(ALLOWED_NODE_IDS) / sizeof(ALLOWED_NODE_IDS[0]),
              "Allowlist count exceeds array length");
#endif
