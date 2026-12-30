# ESP32 / SenseCAP X1 documentation

This guide covers ESP32-S3 firmware, Prometheus metrics, and Grafana operations. **`esp32s3_modular/` (ESP-IDF v5.5.x) is the primary firmware entry point and recommended path for new builds and deployments.** Select and configure one of its examples and reusable components.

## 🔒 Security / Pre-Push History Check

This repo easily attracts Wi-Fi passwords, home SSIDs, Tailscale auth keys, and private IPs in example files and logs. Yes, we learned this the hard way. Before **any `git push` or making a fork public**, audit and scrub sensitive data from both the working tree **and Git commit history**; removing it from the latest files alone is not enough.

## Quick start

Prepare an ESP-IDF v5.5.7 PowerShell environment, an ESP32-S3 board, and USB serial access. To build and flash the plain example:

```powershell
cd esp32s3_modular\examples\esp32s3_plain
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash monitor
```

Replace `COMx` with the actual port. Review `main/app_config.h` for feature selection and `sdkconfig.defaults` for board settings. CSI is disabled by default.

## Primary path and monitoring

`esp32s3_modular/` provides reusable Wi-Fi, Tailscale, Sense camera/microphone, LoRa RX, I²C sensor, Wi-Fi CSI, and HTTP metrics components with multiple examples; start with `esp32s3_plain`. Prometheus metrics are served at `:80/metrics`; `x1_mqtt_exporter/vmagent.snippet.yml` contains a vmagent scrape-job example, and `grafana/esp32_x1_dashboard.json` is the dashboard. See the [firmware guide](../../esp32s3_modular/README.md) and [metrics and operations](metrics-and-ops.md).

## Legacy / Archive — not recommended for new deployments

Root Arduino IDE sketches (`*.ino`, `config.h`) and the older single-purpose `esp32s3_sense/`, `esp32s3_x1_lora_exporter/`, and `esp32s3_x1_tailscale/` directories are retained for reference/compatibility only. Use `esp32s3_modular/` for new deployments.

## Further reading

- [Architecture and components](architecture.md)
- [Metrics and operations](metrics-and-ops.md)
- [日本語ドキュメント](../ja/README.md)
- [Compact LLM-only reference](../forLLM/README.md)
- [Firmware details](../../esp32s3_modular/README.md)
