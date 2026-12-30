# ESP32-S3 & SenseCAP X1 Grafana Dashboard

Grafana 9+ dashboard (`esp32_x1_dashboard.json`) for VictoriaMetrics / Prometheus covering all exporters in this repository.

## Import

1. In Grafana, open **Dashboards → Import**.
2. Upload `esp32_x1_dashboard.json` (or paste its JSON).
3. Select your Prometheus / VictoriaMetrics datasource when prompted for `DS_PROMETHEUS`.
4. Use the top template variables (`instance`, `gateway_id`, `node_id`, `ingest_path`) to filter by `esp32-exporter` target instance, ESP32-S3 gateway, Meshtastic node, or ingest path (`esp32_lora` vs `android_mqtt`).

## Scrape Jobs

- `esp32-exporter` — Scrapes ESP32 / ESP32-S3 host, memory, Sense, and environment sensor metrics (Rows 1–3, filtered by `job="esp32-exporter", instance=~"$instance"`). Supports both legacy `exporter.ino` and ESP-IDF targets.
- `sensecap-x1-lora` — Scrapes SenseCAP MeshTracker X1 LoRa exporter self-metrics (Row 6 `x1_lora_exporter_*`, filtered by `job="sensecap-x1-lora", gateway_id=~"$gateway_id"`) and `esp32_lora` Meshtastic X1 metrics.
- Rows 4 & 5 (`meshtastic_x1_*`) filter by `node_id=~"$node_id", ingest_path=~"$ingest_path"` so `sensecap-x1-lora` (`esp32_lora`) and MQTT (`android_mqtt`) paths render together.

## Rows Included

1. **ESP32-S3 Host & Sense** — Uptime, Wi-Fi/Tailscale connectivity, Wi-Fi RSSI, XIAO Sense camera/LoRa readiness, and PDM microphone RMS ratio.
2. **ESP32-S3 Memory, PSRAM, DMA & Task Stack Watermarks** — Overall/internal heap, PSRAM, DMA heap, and FreeRTOS task stack high water marks.
3. **Environment Sensors (BME280 / BH1750 / Die Temp)** — Ambient temperature, humidity, barometric pressure, illuminance, and ESP32 die temperature.
4. **SenseCAP MeshTracker X1 Telemetry, Environment, GNSS & LocalStats** — Supports both `esp32_lora` (`meshtastic_lora_decoder.cpp`) and `android_mqtt` (`x1_mqtt_exporter/exporter.py`) metric naming schemas simultaneously, including GPS latitude/longitude history (`timeseries`) and a GSI Japan tile `geomap` panel.
5. **LoRa RF Quality & Path Comparison** — RX RSSI/SNR, hop start/limit, packet staleness (`time() - meshtastic_x1_last_seen_timestamp_seconds`), last packet ID, and 5m packet ingest rate across paths.
6. **Exporter Self-Metrics** — Readiness, uptime, MQTT reconnects, dropped nodes, RX/decode rates, decode errors by reason, and unsupported packets by portnum for both `x1_lora_exporter_*` and `x1_exporter_*`.

## Map Tile Attribution

The Row 4 GNSS `geomap` panel uses standard XYZ map tiles provided by the Geospatial Information Authority of Japan (**国土地理院** / GSI):

- Tile URL: `https://cyberjapandata.gsi.go.jp/xyz/std/{z}/{x}/{y}.png`
- Attribution: [国土地理院](https://maps.gsi.go.jp/development/ichiran.html)

## License & Attribution

This repository is licensed under the MIT License (see [../LICENSE](../LICENSE)). Third-party notices and map tile attribution are listed in [../NOTICE](../NOTICE); the dashboard map uses 国土地理院タイル ([地理院タイル](https://maps.gsi.go.jp/development/ichiran.html)).
