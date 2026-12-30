# ESP32 and SenseCAP X1

Firmware, metrics exporters, and a Grafana dashboard for ESP32/ESP32-S3 and SenseCAP X1 telemetry. **`esp32s3_modular/` (ESP-IDF v5.5.x) is the primary and recommended firmware entry point** for new deployments; use its examples, reusable components, and Prometheus metrics integration.

## 🔒 Security / Pre-Push History Check

This repo easily attracts Wi-Fi passwords, home SSIDs, Tailscale auth keys, and private IPs in example files and logs. Yes, we learned this the hard way—ワイもやった. Before **any `git push` or making a fork public**, audit and scrub sensitive data from both the working tree **and Git commit history**; deleting it only from the latest files is not enough.

## Primary firmware: `esp32s3_modular/`

Use the ESP-IDF v5.5.x modular project for new builds and deployments. Start with the `esp32s3_plain` example, then select other board/example configurations as needed. Its reusable components cover Wi-Fi, Tailscale, Sense camera/microphone, LoRa RX, I²C sensors, Wi-Fi CSI, and HTTP metrics.

The firmware's Prometheus endpoint is `:80/metrics`; the repository's `x1_mqtt_exporter/vmagent.snippet.yml` provides the `esp32-exporter` scrape-job example, and `grafana/esp32_x1_dashboard.json` is the dashboard. See [the modular firmware guide](esp32s3_modular/README.md) for the quickstart, components, examples, and CSI metrics.

## Repository map

- `esp32s3_modular/` — **primary firmware** (ESP-IDF v5.5.x), four examples and reusable components.
- `grafana/` — `esp32_x1_dashboard.json` and import guidance.
- `x1_mqtt_exporter/` — Python MQTT-to-Prometheus exporter and vmagent snippet.
- `docs/` — audience-specific Japanese, English, and LLM-only references.

## Legacy / Archive — not recommended for new deployments

- Root Arduino IDE sketches (`*.ino`) and `config.h` are legacy projects; use `esp32s3_modular/` instead.
- `esp32s3_sense/`, `esp32s3_x1_lora_exporter/`, and `esp32s3_x1_tailscale/` are older single-purpose firmware directories retained for reference, not the primary supported path.

## Prerequisites and quickstart

Use Windows PowerShell in an ESP-IDF v5.5.7 environment, with a supported ESP32-S3 board, USB connection, and the board-specific configuration for the chosen example. Select an example and run:

```powershell
cd esp32s3_modular\examples\esp32s3_plain
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash monitor
```

Replace `COMx` with the serial port. Review `app_config.h` and `sdkconfig.defaults` before building. Do not put credentials in documentation or source control. CSI is opt-in by `FEAT_WIFI_CSI`; its SDK configuration remains prepared in the plain example. See the modular README for component/example details.

## Documentation

- [日本語の概要](docs/ja/README.md) · [日本語アーキテクチャ](docs/ja/architecture.md) · [日本語メトリクスと運用](docs/ja/metrics-and-ops.md)
- [English overview](docs/en/README.md) · [English architecture](docs/en/architecture.md) · [English metrics and operations](docs/en/metrics-and-ops.md)
- [LLM-only compact reference](docs/forLLM/README.md)
- [Modular firmware reference](esp32s3_modular/README.md)

## License & Attribution

This repository is licensed under the MIT License (see [LICENSE](LICENSE)). Third-party notices and map tile attribution are in [NOTICE](NOTICE); map tiles are provided by 国土地理院 ([地理院タイル](https://maps.gsi.go.jp/development/ichiran.html)).
