# esp32s3_x1_tailscale

ESP-IDF v5.5.7 firmware for a XIAO ESP32-S3 Sense + Wio-SX1262 two-tier stack. It joins a Tailscale tailnet through [MicroLink](https://components.espressif.com/components/camm2325/microlink) and exports Prometheus metrics. The radio is **strictly RX-only**.

| Port | Path | Content |
|------|------|---------|
| 80 | `/metrics` | Host + Sense metrics: `esp32s3_tailscale_connected`, `xiao_sense_camera_ready`, `xiao_sense_microphone_rms_ratio`, `xiao_sense_lora_radio_ready` |
| 80 | `/snapshot.jpg` | OV2640 JPEG (QVGA) |
| 9102 | `/metrics` | SenseCAP X1 LoRa RX metrics only, `ingest_path="esp32_lora"` |

## Access control
With `ALLOW_LAN_HTTP 0` (default) each request's local socket address (`getsockname` on `httpd_req_to_sockfd`, IPv4-mapped `::ffff:a.b.c.d` unwrapped) must equal the MicroLink VPN IP. Otherwise, or when the VPN is down, the server answers `403 Forbidden`. This applies to `:80` and `:9102`.

## Hardware pins (XIAO ESP32-S3, D0-D10)
SX1262: DIO1=GPIO2, RST=3, BUSY=4, CS=5, RF_SW (RXEN, HIGH)=6, SCK=7, MISO=8, MOSI=9. Sense B2B: camera on GPIO 10-18/38-40/47/48, PDM mic CLK/DIN = GPIO 42/41.

## LoRa
Meshtastic JP `LONG_FAST` slot 12: 923.375 MHz, BW 250 kHz, SF11, CR 4/5, sync word `0x2B`, preamble 16, explicit header, CRC on, DIO3 1.8 V TCXO, DCDC, DIO2 RF switch, boosted RX gain, continuous RX. `LORA_TX_ENABLED` is fixed to 0 (`#error` otherwise) and the driver contains no transmit opcode. AES-CTR is unauthenticated: decoded data is not proof of sender identity.

## Build
```powershell
A:\ESP-IDF\export.ps1
cd esp32s3_x1_tailscale
copy main\secrets.example.h main\secrets.h   # edit locally, git-ignored
idf.py set-target esp32s3
idf.py build flash monitor
```
Secrets (Wi-Fi passwords, Tailscale auth key) are never logged. With an empty `TAILSCALE_AUTH_KEY` the interactive login URL is printed to the console. Up to three Wi-Fi slots are tried round-robin; empty slots are skipped, and MicroLink is rebound after each reconnect.

## Notes
- Requires 8 MB flash and 8 MB octal PSRAM (see `sdkconfig.defaults`).
- Tailnet IP is compared in host byte order as returned by `microlink_get_vpn_ip`.
- Not yet compiled on target: verify the MicroLink calls `microlink_parse_ip`, `microlink_set_priority_peer` and `microlink_get_auth_url` against the fetched component header.
