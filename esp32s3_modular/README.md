# `esp32s3_modular`

Active ESP-IDF v5.5.7 firmware, organized as eight optional components and four board/example configurations. It is the current modular implementation; sibling and legacy projects are not modified by this tree.

## 🔒 Security / Pre-Push History Check

This repo easily attracts Wi-Fi passwords, home SSIDs, Tailscale auth keys, and private IPs in example files and logs. Yes, we learned this the hard way—ワイもやった. Before **any `git push` or making a fork public**, audit and scrub sensitive data from both the working tree **and Git commit history**; removing it from the latest files alone is not enough.

## Layout

- `components/feat_wifi_multi/` — multi-SSID station, reconnect handling, SNTP hooks.
- `components/feat_tailscale/` — MicroLink startup/rebind and Tailnet-only HTTP address guard.
- `components/feat_sense_camera/`, `feat_sense_mic/` — XIAO S3 Sense camera and PDM microphone.
- `components/feat_lora_x1_rx/` — receive-only SX1262/X1 telemetry.
- `components/feat_i2c_sensors/` — BME280, BH1750, and chip temperature.
- `components/feat_wifi_csi/` — passive Wi-Fi CSI collection.
- `components/feat_metrics_httpd/` — Prometheus endpoints (`:80/metrics`; optional X1 `:9102/metrics`).
- `examples/esp32s3_plain/`, `esp32s3_bme_bh1750/`, `xiao_s3_sense_only/`, `xiao_s3_sense_x1/` — selectable builds.

Each example declares only the components it needs in its `CMakeLists.txt`. Feature defaults are in `examples/*/main/app_config.h`: metrics `FEAT_CHIP_TEMP`, `FEAT_METRIC_HEAP_TOTAL`, `FEAT_METRIC_RESET_REASON`, `FEAT_METRIC_CPU_FREQ`, `FEAT_METRIC_TASKS_COUNT`, `FEAT_METRIC_NVS_STATS`, `FEAT_METRIC_BUILD_INFO`, and `FEAT_METRIC_WIFI_DETAIL` are on; `FEAT_LWIP_STATS` and `FEAT_WIFI_CSI` are off. Board-specific sensor, camera, microphone, LoRa, and Tailscale switches vary by example. In the plain example `feat_wifi_csi` stays in CMake and `CONFIG_ESP_WIFI_CSI_ENABLED=y` stays in `sdkconfig.defaults`; changing `FEAT_WIFI_CSI` to `1` enables the prepared CSI path.

## Build and hostname

From an ESP-IDF v5.5.7 PowerShell environment:

```powershell
cd esp32s3_modular\examples\esp32s3_plain
$env:TAILSCALE_HOSTNAME_OVERRIDE = "esp32s3-lab"
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash monitor
```

The override is optional and is a local hostname, not a credential. Clear it with `Remove-Item Env:TAILSCALE_HOSTNAME_OVERRIDE` when no longer needed. Configure private Wi-Fi/Tailscale settings locally; do not commit or publish credentials.

## PSRAM and MicroLink

The plain example enables Octal PSRAM use but also sets `CONFIG_SPIRAM_IGNORE_NOTFOUND=y`. Boards without PSRAM can boot with reduced memory capabilities; PSRAM metrics report zero and PSRAM-dependent camera/large-buffer operations may be unavailable. MicroLink MapResponse requires PSRAM: without it, that operation cannot be served successfully. Use a PSRAM-equipped board for full MapResponse support.

With `FEAT_TAILSCALE=1`, HTTP access is restricted to the local Tailscale address unless the firmware's explicit LAN policy is changed. Tailnet Lock is a tailnet-side security control; it does not replace local device configuration. LoRa support is RX-only; no transmit operation is provided.

## Further reading

- [日本語ドキュメント](../docs/ja/README.md)
- [English documentation](../docs/en/README.md)
- [LLM-only reference](../docs/forLLM/README.md)
