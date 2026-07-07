# Architecture decisions for ESP32 BME280 Prometheus Exporter

## Architecture Selection: Pull-based Prometheus Exporter
- **Decision**: ESP32上で `WebServer` を立ち上げ、PrometheusサーバーからのHTTPスクレイプ（`/metrics`）に応答する方式を採用する。
- **Rationale**: プッシュ型（Pushgateway）と比較して構成が単純であり、ローカルネットワーク内での運用に適しているため。

## Network Config & Secret Management
- **Decision**: `secrets.h` を作成し、そこにWi-FiのSSIDおよびPassword、さらに将来の拡張用（Gemini Grounding APIキーなど）のプレースホルダーを配置して管理する。

## Web Server Details
- **Decision**: `WebServer.h` を使用し、ポート `80` で動作させる。
- **Endpoints**:
  - `/` : デバイスのステータスやBME280の現在値を簡易表示するHTML。
  - `/metrics` : Prometheus形式のプレーンテキスト。

## Metric Definition
- `esp32_temperature_celsius` (gauge) : 温度
- `esp32_humidity_percent` (gauge) : 湿度
- `esp32_pressure_hectopascals` (gauge) : 気圧
- `esp32_illuminance_lux` (gauge) : 照度

