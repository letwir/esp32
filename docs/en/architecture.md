# Architecture

## Active firmware

`esp32s3_modular/` is organized as ESP-IDF v5.5.7 components. Each example's top-level `CMakeLists.txt` selects only the components it uses.

- `feat_wifi_multi`: Wi-Fi station, multi-SSID rotation, reconnect, and time-sync hooks.
- `feat_tailscale`: MicroLink startup/rebind and Tailnet-address HTTP restriction.
- `feat_sense_camera` / `feat_sense_mic`: XIAO S3 Sense camera and PDM microphone.
- `feat_lora_x1_rx`: X1 / SX1262 LoRa receive and telemetry. It has no transmit feature.
- `feat_i2c_sensors`: BME280, BH1750, and chip temperature.
- `feat_wifi_csi`: passive observation of received Wi-Fi CSI.
- `feat_metrics_httpd`: Prometheus-format HTTP metrics.

The four examples are `esp32s3_plain`, `esp32s3_bme_bh1750`, `xiao_s3_sense_only`, and `xiao_s3_sense_x1`. Feature macros live in each `examples/<name>/main/app_config.h`.

## Feature switches

Default on in all examples: `FEAT_CHIP_TEMP=1`, `FEAT_METRIC_HEAP_TOTAL=1`, `FEAT_METRIC_RESET_REASON=1`, `FEAT_METRIC_CPU_FREQ=1`, `FEAT_METRIC_TASKS_COUNT=1`, `FEAT_METRIC_NVS_STATS=1`, `FEAT_METRIC_BUILD_INFO=1`, and `FEAT_METRIC_WIFI_DETAIL=1`. Default off: `FEAT_LWIP_STATS=0` (`CONFIG_LWIP_STATS` is also disabled) and `FEAT_WIFI_CSI=0`. Camera, microphone, LoRa, environmental sensors, and Tailscale switches vary by example.

The plain example retains `feat_wifi_csi` in its CMake requirements and `CONFIG_ESP_WIFI_CSI_ENABLED=y` in `sdkconfig.defaults`. Set `FEAT_WIFI_CSI` to `1` to activate the prepared CSI path.

## Memory and network boundaries

The plain example is configured for Octal PSRAM, with `CONFIG_SPIRAM_IGNORE_NOTFOUND=y` so basic boot tolerates boards without PSRAM. Without PSRAM, PSRAM metrics are zero and PSRAM-dependent operations such as camera buffering are limited. MicroLink MapResponse requires PSRAM and is unavailable without it.

With Tailscale enabled, HTTP requests are allowed by default only when the socket's local address matches the Tailscale address. Tailnet Lock is a separate tailnet-side control. The LoRa component is receive-only.
