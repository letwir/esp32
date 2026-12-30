# Metrics and operations

## Scraping

Regular firmware metrics are exposed at `:80/metrics`. vmagent scrapes this endpoint through its `esp32-exporter` job every 10 seconds. Use the job in `x1_mqtt_exporter/vmagent.snippet.yml`, with a device address reachable from vmagent. The Grafana dashboard is `grafana/esp32_x1_dashboard.json`.

Core values include uptime, free heap, Wi-Fi connection/RSSI, and Tailscale connection. Optional groups include:

- Memory/tasks: free, minimum-free, and largest-block internal heap and PSRAM; free DMA heap; per-task stack high-water marks; optional total heap.
- System: reset reason, CPU frequency, task count, NVS used/free/total entries, and build information.
- Wi-Fi detail (`FEAT_METRIC_WIFI_DETAIL=1`): channel, bandwidth in MHz, PHY information, configured TX power, and cumulative disconnects.
- Optional sensors: BME280 temperature/humidity/pressure, BH1750 illuminance, chip temperature, Sense camera readiness and microphone RMS, and X1 LoRa readiness.
- CSI (`FEAT_WIFI_CSI=1`): readiness, received-frame count, mean amplitude, and motion score.
- lwIP (`FEAT_LWIP_STATS=1`): packet counts by protocol/direction, drops, and errors. Disabled by default.

CPU frequency and task count are not CPU utilization. No RunTimeStats-derived CPU-load metric is exposed.

## Wi-Fi and CSI

Wi-Fi detail reports channel, bandwidth, PHY, configured transmit power, and disconnects while available. Connection-dependent fields may be absent or invalid when disconnected. CSI is passive reception/measurement; it does not transmit or inject packets. `FEAT_WIFI_CSI` defaults to `0`, while the plain example keeps `feat_wifi_csi` in CMake and `CONFIG_ESP_WIFI_CSI_ENABLED=y`; setting the macro to `1` enables the prepared path. CSI samples are handled with rate limiting.

## PSRAM, Tailscale, and hostname

MicroLink MapResponse requires PSRAM. The plain example tolerates missing PSRAM for basic boot, but PSRAM metrics then read zero and MapResponse is unavailable. Check board PSRAM configuration and capabilities.

When Tailscale is enabled, HTTP is restricted to the Tailnet address by default. Manage Tailnet Lock at the tailnet level and retain device-side controls. Optional hostname override in PowerShell:

```powershell
$env:TAILSCALE_HOSTNAME_OVERRIDE = "esp32s3-lab"
cd esp32s3_modular\examples\esp32s3_plain
idf.py build
Remove-Item Env:TAILSCALE_HOSTNAME_OVERRIDE
```

Do not include credentials in the hostname. LoRa is RX-only; do not add or invoke transmit operations.

## Grafana

In Grafana 9+, import `grafana/esp32_x1_dashboard.json` and select a Prometheus/VictoriaMetrics data source. Use variables such as the `esp32-exporter` instance and gateway ID to filter targets. The [LLM-only reference](../forLLM/README.md) lists all metric names.
