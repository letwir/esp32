# ESP32 and SenseCAP X1

Firmware, metrics exporters, and a Grafana dashboard for ESP32/ESP32-S3 and SenseCAP X1 telemetry. The maintained ESP-IDF firmware is `esp32s3_modular/`; Arduino sketches and earlier firmware directories remain for compatibility/reference.

## 🔒 Security / Pre-Push History Check

This repo easily attracts Wi-Fi passwords, home SSIDs, Tailscale auth keys, and private IPs in example files and logs. Yes, we learned this the hard way—ワイもやった. Before **any `git push` or making a fork public**, audit and scrub sensitive data from both the working tree **and Git commit history**; deleting it only from the latest files is not enough.

## Repository map

- `esp32s3_modular/` — active ESP-IDF v5.5.7 modular firmware, four examples, eight components.
- `grafana/` — `esp32_x1_dashboard.json` and import guidance.
- `x1_mqtt_exporter/` — Python MQTT-to-Prometheus exporter and vmagent snippet.
- `*.ino` — legacy Arduino sketches at the repository root.
- `esp32s3_sense/`, `esp32s3_x1_lora_exporter/`, `esp32s3_x1_tailscale/` — prior/specialized firmware projects; not the active modular tree.
- `docs/` — audience-specific Japanese, English, and LLM-only references.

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
