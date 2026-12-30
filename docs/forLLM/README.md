@type=text/POLYGLYPH; @v=1.4.2-draft; @codec=nearest_ancestor(POLYGLYPH.md); @audience=LLM-only; @authority=representation-only

📚=[POLYGLYPH.md](../../POLYGLYPH.md) := root semantics; source configuration wins on conflict. 🧠+automated agents audience; this=compact factual index≠end-user guidance.

## 🔒 Pre-Push / Pre-Public Security Invariant

MUST, before any `git push` or repository/fork visibility change: audit working-tree files and scan historical revisions using `git log` / `git grep` for Wi-Fi passwords, home SSIDs, Tailscale auth keys, private IPs, and other sensitive data; scrub any findings retroactively from Git history before pushing or publishing. Removing a secret from the current tree alone is insufficient. This repository readily attracts such data in examples and logs.

## 🗺️ Active tree and paths

- Primary firmware entry point for new deployments := `esp32s3_modular/` (ESP-IDF v5.5.x); quickstart example=`esp32s3_plain`; components⊆`esp32s3_modular/components/`; examples⊆`esp32s3_modular/examples/`.
- Examples ∈ {`esp32s3_plain`, `esp32s3_bme_bh1750`, `xiao_s3_sense_only`, `xiao_s3_sense_x1`}.
- HTTP metrics=`:80/metrics`; Grafana dashboard=`grafana/esp32_x1_dashboard.json`; MQTT exporter=`x1_mqtt_exporter/`; vmagent scrape snippet=`x1_mqtt_exporter/vmagent.snippet.yml`.
- Legacy / Archive (not recommended for new deployments): root Arduino IDE `*.ino` sketches and `config.h`; older single-purpose `esp32s3_sense/`, `esp32s3_x1_lora_exporter/`, `esp32s3_x1_tailscale/`.
- Human docs: [Japanese](../ja/README.md), [English](../en/README.md), [modular firmware](../../esp32s3_modular/README.md).

## ⚙️ Feature defaults

- Across examples, default `1` := `FEAT_CHIP_TEMP`, `FEAT_METRIC_HEAP_TOTAL`, `FEAT_METRIC_RESET_REASON`, `FEAT_METRIC_CPU_FREQ`, `FEAT_METRIC_TASKS_COUNT`, `FEAT_METRIC_NVS_STATS`, `FEAT_METRIC_BUILD_INFO`, `FEAT_METRIC_WIFI_DETAIL`.
- Default `0` := `FEAT_LWIP_STATS` (`CONFIG_LWIP_STATS` disabled) ∧ `FEAT_WIFI_CSI`.
- Example-specific: plain=`FEAT_TAILSCALE=1`; camera/mic/LoRa/BME280/BH1750=`0`; BME/BH1750 example enables both sensors; Sense-only enables camera+mic; Sense-X1 also enables RX LoRa.
- Plain retains `feat_wifi_csi` in `main/CMakeLists.txt` ∧ `CONFIG_ESP_WIFI_CSI_ENABLED=y` in `sdkconfig.defaults`; `FEAT_WIFI_CSI=1`⇒activate already-configured component. MUST_NOT(remove these prerequisites when toggling CSI).

## 🛠️ PowerShell build/flash

ESP-IDF v5.5.7 PowerShell environment; `COMx`=actual serial-port placeholder. Commands build/flash only when explicitly run by operator; this task does not run them.

```powershell
cd esp32s3_modular\examples\esp32s3_plain
$env:TAILSCALE_HOSTNAME_OVERRIDE = "esp32s3-lab"
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash monitor
```

`TAILSCALE_HOSTNAME_OVERRIDE` optional∧selects advertised local hostname only. MUST_NOT(put secrets, tokens, passwords, auth keys, or real credentials in docs, examples, logs, or responses). `secrets.h` and `esp32s3_modular/secrets.h` MUST_NOT(read|expose).

## 📈 Metrics catalog (`:80/metrics`)

All listed metric names emitted by active HTTP metrics component iff stated feature/data source available. Most host metrics carry `gateway_id`; task stacks also carry `task`; build info carries version/IDF/chip-revision labels. Conditional feature metrics may be absent.

- Core: `esp32s3_uptime_seconds`, `esp32s3_heap_free_bytes`, `esp32s3_heap_min_free_bytes`, `esp32s3_wifi_connected`, `esp32s3_wifi_rssi_dbm`, `esp32s3_tailscale_connected` (Tailscale-enabled build).
- Internal/PSRAM/DMA memory and stacks: `esp32_internal_heap_total_bytes` (when `FEAT_METRIC_HEAP_TOTAL=1`), `esp32_psram_total_bytes`, `esp32_dma_heap_total_bytes`, `esp32_internal_heap_free_bytes`, `esp32_internal_heap_min_free_bytes`, `esp32_internal_heap_largest_block_bytes`, `esp32_psram_free_bytes`, `esp32_psram_min_free_bytes`, `esp32_psram_largest_block_bytes`, `esp32_dma_heap_free_bytes`, `esp32_task_stack_high_water_mark_bytes` (label `task`; count/records bounded by implementation).
- Reset/CPU/tasks/NVS/build (respective `FEAT_METRIC_*` switches): `esp32_reset_reason`, `esp32_reset_reason_info` (label `reason`), `esp32_cpu_freq_hz`, `esp32_tasks_count`, `esp32_nvs_entries_used`, `esp32_nvs_entries_free`, `esp32_nvs_entries_total`, `esp32_build_info` (labels `app_version`, `idf_version`, `chip_rev`). CPU frequency ∧ task count ≠ CPU utilization; no RunTimeStats CPU-load metric.
- Wi-Fi detail (`FEAT_METRIC_WIFI_DETAIL=1`): `esp32s3_wifi_channel`, `esp32s3_wifi_bandwidth_mhz`, `esp32s3_wifi_phy_info` (label `phy`), `esp32s3_wifi_tx_power_dbm`, `esp32s3_wifi_disconnects_total`. Connection-dependent fields may be absent while disconnected.
- CSI (`FEAT_WIFI_CSI=1` ∧ SDK CSI enabled): `esp32s3_wifi_csi_ready`, `esp32s3_wifi_csi_frames_total`, `esp32s3_wifi_csi_amplitude_mean`, `esp32s3_wifi_csi_motion_score`, `esp32s3_wifi_csi_motion_score_max`, `esp32s3_wifi_csi_motion_score_stddev`, `esp32s3_wifi_csi_amplitude_variance`, `esp32s3_wifi_csi_motion_peak_timestamp_seconds`, `esp32s3_wifi_csi_src_frames_total` (labels `gateway_id`, `src_mac`). Window statistics use a 10-second sliding window. Peak timestamp is SNTP-synchronized Unix epoch seconds at millisecond precision (`%.3f`); before SNTP synchronization it is `0.000`. Per-source frame counts include known transmitters only: the associated AP BSSID is auto-registered and an optional allowlist can add up to 8 MAC addresses. `src_frames_total` intentionally has a distinct name from `frames_total` to prevent Prometheus double-counting.
- Optional board/sensor data: `xiao_sense_microphone_rms_ratio`, `xiao_sense_camera_ready`, `xiao_sense_lora_radio_ready`, `esp32_temperature_celsius`, `esp32_humidity_percent`, `esp32_pressure_hectopascals`, `esp32_illuminance_lux`, `esp32_chip_temperature_celsius`.
- lwIP (`FEAT_LWIP_STATS=1` ∧ lwIP stats enabled): `esp32_lwip_packets` (labels `protocol`, `direction`=`tx|rx`), `esp32_lwip_drops` (label `protocol`), `esp32_lwip_errors` (label `protocol`). Default off.

`xiao_sense_*` metrics ∧ `:9102/metrics` conditional on relevant Sense/X1 components. RX LoRa endpoint adds `x1_lora_exporter_protobuf_decode_errors_total` (label `reason`), `x1_lora_exporter_unsupported_packets_total` (label `portnum`), and per-node `meshtastic_x1_rx_rssi_dbm`, `meshtastic_x1_rx_snr_db`, `meshtastic_x1_hop_start`, `meshtastic_x1_hop_limit`, `meshtastic_x1_last_packet_id`, `meshtastic_x1_last_seen_timestamp_seconds`, and `meshtastic_x1_packets_total`. Node-info families: `meshtastic_x1_nodeinfo_hardware_model`, `meshtastic_x1_nodeinfo_role`, `meshtastic_x1_nodeinfo_is_licensed`, and `meshtastic_x1_nodeinfo_is_unmessagable`. Decoded payload families use `meshtastic_x1_<prefix>_<field>` for numeric values present in packet. Prefixes := `device`, `environment`, `air_quality`, `power`, `local_stats`, `health`, `position`. Fixed position fields := `position_latitude_degrees`, `position_longitude_degrees`, `position_altitude_meters`, `position_time_seconds`, `position_location_source`, `position_altitude_source`, `position_timestamp_seconds`, `position_timestamp_millis_adjust`, `position_altitude_hae_meters`, `position_altitude_geoidal_separation_meters`, `position_pdop`, `position_hdop`, `position_vdop`, `position_gps_accuracy_mm`, `position_ground_speed_mps`, `position_ground_track_degrees`, `position_fix_quality`, `position_fix_type`, `position_sats_in_view`, `position_sensor_id`, `position_next_update_seconds`, `position_seq_number`, and `position_precision_bits`. Other fixed payload field suffixes enumerated in `esp32s3_modular/components/feat_lora_x1_rx/meshtastic_lora_decoder.cpp` (device: battery/voltage/channel/air-utilization/uptime; environment: sensor, weather, radiation, rainfall, soil, ADC, lightning; air quality: particulate, particle-count, CO2, humidity/temperature, VOC/NOx; power: channel 1–8 voltage/current; local stats: uptime, utilization, packet/node/heap/noise counters; health: heart rate, SpO2, temperature). Values appear iff decoded and present. Position export can be disabled. Standalone `x1_mqtt_exporter/` has separate `x1_exporter_*` self-metrics and dynamically schema-derived `meshtastic_x1_*` families; see its source/dashboard for that independent exporter. MUST_NOT(infer CPU load metric from task count or frequency).

## 🧭 Runtime and integration invariants

- MicroLink MapResponse requires PSRAM. Plain example enables Octal PSRAM ∧ `CONFIG_SPIRAM_IGNORE_NOTFOUND=y`; absent PSRAM tolerated for basic boot, but PSRAM metrics read zero ∧ MapResponse/other PSRAM-dependent work unavailable. Camera frame buffering also needs PSRAM.
- CSI=passive reception/measurement, not packet injection or transmission. Callback uses rate-limited/aggregated sample handling; preserve passive-only semantics.
- `feat_lora_x1_rx` is strictly RX-only. MUST_NOT(add, document as available, or invoke LoRa TX behavior).
- Tailscale enabled⇒HTTP Tailnet-address guarded by default. Tailnet Lock configured/managed at tailnet level; not substitute for local controls.
- vmagent scrapes device's `esp32-exporter` job at `:80/metrics` every 10s. Integrate `esp32-exporter` scrape job from `x1_mqtt_exporter/vmagent.snippet.yml` into vmagent scrape configuration; set target to device address reachable by vmagent. Grafana dashboard=`grafana/esp32_x1_dashboard.json`.
