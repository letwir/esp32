#ifndef X1_SECRETS_H
#define X1_SECRETS_H
#include <cstddef>
#include <cstdint>
// Copy this to secrets.h inside this sketch directory. Fill locally; do not
// commit the copy. No runtime credentials belong in source control.
// Up to 3 Wi-Fi networks (WiFiMulti). Leave unused slots as empty strings.
#define WIFI_SSID_1 ""
#define WIFI_PASSWORD_1 ""
#define WIFI_SSID_2 ""
#define WIFI_PASSWORD_2 ""
#define WIFI_SSID_3 ""
#define WIFI_PASSWORD_3 ""
constexpr char NTP_SERVER[] = "pool.ntp.org";
// Public Meshtastic default shorthand, NOT a private key. Replace locally with
// exactly 16 or 32 raw bytes to receive an authorized private channel.
constexpr std::uint8_t LORA_PSK[] = {0x01};
constexpr char LORA_CHANNEL_NAME[] = "LongFast";
constexpr bool EXPORT_POSITION = false;
// Empty allowlist permits up to 16 distinct nodes. For a restricted deployment,
// replace the sentinel with actual numeric node IDs and set the count below.
constexpr std::uint32_t ALLOWED_NODE_IDS[] = {0};
constexpr std::size_t ALLOWED_NODE_COUNT = 0;
static_assert(ALLOWED_NODE_COUNT <= sizeof(ALLOWED_NODE_IDS) / sizeof(ALLOWED_NODE_IDS[0]),
              "Allowlist count exceeds array length");
#endif
