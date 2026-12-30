#pragma once

#include <cstddef>
#include <cstdint>

#define WIFI_SSID_1 ""
#define WIFI_PASSWORD_1 ""
#define WIFI_SSID_2 ""
#define WIFI_PASSWORD_2 ""
#define WIFI_SSID_3 ""
#define WIFI_PASSWORD_3 ""

#define TAILSCALE_AUTH_KEY ""
#define TAILSCALE_HOSTNAME "esp32s3-node"
#define TAILSCALE_PRIORITY_PEER_IP ""

constexpr char NTP_SERVER[] = "pool.ntp.org";

#define LORA_PSK_BYTES 0x01
#define LORA_PSK {LORA_PSK_BYTES}
#define LORA_CHANNEL_NAME "LongFast"

#define ALLOW_LAN_HTTP 0
#define EXPORT_POSITION 0

constexpr std::uint32_t ALLOWED_NODE_IDS[] = {0};
constexpr std::size_t ALLOWED_NODE_COUNT = 0;
static_assert(ALLOWED_NODE_COUNT <= sizeof(ALLOWED_NODE_IDS) / sizeof(ALLOWED_NODE_IDS[0]),
              "ALLOWED_NODE_COUNT exceeds ALLOWED_NODE_IDS capacity");
