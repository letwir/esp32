# Metrics and operations

## Scraping

Regular firmware metrics are exposed at `:80/metrics`. vmagent scrapes this endpoint through its `esp32-exporter` job every 10 seconds. Use the job in `x1_mqtt_exporter/vmagent.snippet.yml`, with a device address reachable from vmagent. The Grafana dashboard is `grafana/esp32_x1_dashboard.json`.

Core values include uptime, free heap, Wi-Fi connection/RSSI, and Tailscale connection. Optional groups include:

- Memory/tasks: free, minimum-free, and largest-block internal heap and PSRAM; free DMA heap; per-task stack high-water marks; optional total heap.
- System: reset reason, CPU frequency, task count, NVS used/free/total entries, and build information.
- Wi-Fi detail (`FEAT_METRIC_WIFI_DETAIL=1`): channel, bandwidth in MHz, PHY information, configured TX power, and cumulative disconnects.
- Optional sensors: BME280 temperature/humidity/pressure, BH1750 illuminance, chip temperature, Sense camera readiness and microphone RMS, and X1 LoRa readiness.
- CSI (`FEAT_WIFI_CSI=1`): nine metrics—readiness, cumulative received frames, mean amplitude, motion score, 10-second-window motion-score maximum and standard deviation, amplitude variance, motion-peak timestamp, and per-source frame counts.
- lwIP (`FEAT_LWIP_STATS=1`): packet counts by protocol/direction, drops, and errors. Disabled by default.

CPU frequency and task count are not CPU utilization. No RunTimeStats-derived CPU-load metric is exposed.

## Wi-Fi and CSI

Wi-Fi detail reports channel, bandwidth, PHY, configured transmit power, and disconnects while available. Connection-dependent fields may be absent or invalid when disconnected. CSI is passive reception/measurement; it does not transmit or inject packets. `FEAT_WIFI_CSI` defaults to `0`, while the plain example keeps `feat_wifi_csi` in CMake and `CONFIG_ESP_WIFI_CSI_ENABLED=y`; setting the macro to `1` enables the prepared path. CSI samples are handled with rate limiting.

### CSI metric details

With CSI enabled, the existing metrics are `esp32s3_wifi_csi_ready`, `esp32s3_wifi_csi_frames_total`, `esp32s3_wifi_csi_amplitude_mean`, and `esp32s3_wifi_csi_motion_score`. The additional 10-second sliding-window metrics are:

- `esp32s3_wifi_csi_motion_score_max` — maximum motion score in the window.
- `esp32s3_wifi_csi_motion_score_stddev` — motion-score standard deviation in the window.
- `esp32s3_wifi_csi_amplitude_variance` — amplitude variance in the window.
- `esp32s3_wifi_csi_motion_peak_timestamp_seconds` — Unix epoch timestamp of the window's motion peak, SNTP-synchronized and emitted with millisecond precision (`%.3f`); `0.000` before time sync.
- `esp32s3_wifi_csi_src_frames_total{gateway_id,src_mac}` — cumulative CSI frames from known transmitters only. The associated AP BSSID is auto-registered; an optional allowlist adds up to 8 MAC addresses. The distinct `src_frames_total` name (not `frames_total`) prevents Prometheus double-counting.

All window statistics are calculated over a 10-second sliding window at scrape time. CSI remains passive reception/measurement.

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
