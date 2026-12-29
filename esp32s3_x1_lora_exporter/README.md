# esp32s3_x1_lora_exporter

Receive-only Meshtastic/SenseCAP X1 LoRa exporter for a **two-tier** XIAO ESP32-S3 stack:

| Tier | Hardware | Connector |
|------|----------|-----------|
| 1 | XIAO ESP32-S3 + **Sense** expansion (PDM mic, OV2640 camera) | B2B (GPIO 38-42 and camera pins) |
| 2 | **Wio-SX1262** LoRa module | D0-D10 side headers |

The sketch is **strictly RX-only**: `#define LORA_TX_ENABLED 0` plus a compile-time `#error` if it is changed. The firmware never transmits.

## HTTP endpoints

| Port | Path | Content |
|------|------|---------|
| `9102` | `/metrics` | **Only** SenseCAP X1 LoRa RX metrics and exporter self-metrics, all labelled `ingest_path="esp32_lora"` |
| `80` | `/metrics` | `esp32s3_*` host metrics plus `xiao_sense_microphone_rms_ratio`, `xiao_sense_camera_ready`, `xiao_sense_lora_radio_ready` |
| `80` | `/snapshot.jpg` | Latest QVGA JPEG from the Sense camera (503 if the camera is not ready) |

## Pin table (`LORA_PIN_LAYOUT_D0_D10 1`, default)

| Wio-SX1262 signal | XIAO pin | Sketch constant |
|-------------------|----------|-----------------|
| DIO1 | D1 | `LORA_DIO1` |
| RST | D2 | `LORA_RST` |
| BUSY | D3 | `LORA_BUSY` |
| NSS / CS | D4 | `LORA_CS` |
| RF switch (RXEN) | D5 | `LORA_RF_SW` |
| SCK | D8 | `LORA_SCK` |
| MISO | D9 | `LORA_MISO` |
| MOSI | D10 | `LORA_MOSI` |

Sense B2B resources (enabled when `ENABLE_SENSE_PERIPHERALS 1`, which follows the D0-D10 layout; pins match `esp32s3_sense/esp32s3_sense.ino`):

| Function | GPIO |
|----------|------|
| PDM mic CLK / DATA | 42 / 41 |
| Camera SCCB SDA / SCL | 40 / 39 |
| Camera VSYNC | 38 |
| Camera XCLK, HREF, PCLK | 10, 47, 13 |
| Camera D0-D7 | 15, 17, 18, 16, 14, 12, 11, 48 |

Fallback `LORA_PIN_LAYOUT_D0_D10 0` (single-tier SX1262 on the B2B connector; Sense is disabled because the pins collide): CS=41, DIO1=39, RST=42, BUSY=40, RF_SW=38, SCK=7, MISO=8, MOSI=9.

## Arduino IDE build

1. Install the **esp32 by Espressif** board package (3.x, provides `ESP_I2S.h`, `esp_camera.h`).
2. Install the **RadioLib** library (Library Manager).
3. Board: *XIAO_ESP32S3*. Set **PSRAM: OPI PSRAM** (required for the camera frame buffer), USB CDC as you prefer.
4. Copy `secrets.example.h` to `secrets.h` in this folder and fill in up to 3 Wi-Fi networks (`WIFI_SSID_1`/`WIFI_PASSWORD_1` through `WIFI_SSID_3`/`WIFI_PASSWORD_3`; leave unused slots as `""`), NTP server, channel name, PSK and (optionally) the node allowlist. The sketch registers all non-empty slots with `WiFiMulti` (legacy `WIFI_SSID`/`WIFI_PASSWORD` still works as a fallback for slot 1 when `WIFI_SSID_1` is not defined). Never commit `secrets.h`. The default PSK `0x01` is the public Meshtastic shorthand, not a secret.
5. Open `esp32s3_x1_lora_exporter.ino` (keep `meshtastic_lora_decoder.{h,cpp}` next to it), verify and upload.
6. Check `http://<ip>:80/metrics` and `http://<ip>:9102/metrics`.

Defaults: 923.375 MHz (Meshtastic JP `LONG_FAST` default slot 12), BW 250 kHz, SF11, CR 4/5 (adjust `initialize_radio()` for your channel plan).

## Host tests

```
g++ -std=c++17 -Wall -Wextra -Werror meshtastic_lora_decoder.cpp test_decoder.cpp -o test_decoder
./test_decoder
```

Delete the produced executable afterwards.

## vmagent.yml

```yaml
scrape_configs:
  - job_name: xiao_sense_host
    scrape_interval: 15s
    metrics_path: /metrics
    static_configs:
      - targets: ["<esp32-ip>:80"]
  - job_name: x1_lora_exporter
    scrape_interval: 30s
    metrics_path: /metrics
    static_configs:
      - targets: ["<esp32-ip>:9102"]
```

Port 9102 series already carry `ingest_path="esp32_lora"`; keep it separate from any other X1 ingest path to avoid double counting.

## Japan TELEC pre-TX checklist

This firmware does not transmit. Complete this checklist **before** any transmission-capable build or any use of the radio with a transmitter attached:

- [ ] Module/radio carries a Japanese technical conformity mark (TELEC / 技適) for the exact module and antenna; Wio-SX1262 is often sold without it.
- [ ] Frequency (920 MHz band channel plan), bandwidth, power and duty cycle comply with ARIB STD-T108.
- [ ] Antenna is the certified type; no gain beyond the approved value.
- [ ] Carrier-sense/duty-cycle rules (LBT where required) are implemented.
- [ ] Region/channel settings match the Japan (JP) Meshtastic preset.
- [ ] No amateur-radio-only configuration is used without a licence.
- [ ] `LORA_TX_ENABLED` change is a deliberate, reviewed source change; the `#error` guard is removed only after all items above are satisfied.
- [ ] Only authorised private-channel PSKs are used; traffic is not decrypted without permission.
