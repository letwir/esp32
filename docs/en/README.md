# ESP32 / SenseCAP X1 documentation

This guide covers the active ESP32-S3 firmware, Prometheus metrics, and Grafana operations. The current modular firmware is `esp32s3_modular/` (ESP-IDF v5.5.7), distinct from legacy Arduino sketches and earlier `esp32s3_*` directories.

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

## Further reading

- [Architecture and components](architecture.md)
- [Metrics and operations](metrics-and-ops.md)
- [日本語ドキュメント](../ja/README.md)
- [Compact LLM-only reference](../forLLM/README.md)
- [Firmware details](../../esp32s3_modular/README.md)
