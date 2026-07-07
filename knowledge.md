<api id="prometheus-esp32-exporter">
# Prometheus Exporter on ESP32
## Context
ESP32 (XIAO ESP32S3) を使用して、Prometheusがスクレイプ可能なメトリクスサーバーを構築する。

## Finding
- ESP32の `WebServer.h` を用いて、特定ポート（デフォルト 80）でHTTPサーバーを立ち上げ、`/metrics` パスへのGETリクエストに対してテキスト形式のメトリクスを返却する。
- Prometheusのテキストフォーマット仕様：
  ```text
  # HELP esp32_temperature_celsius Temperature from BME280 in Celsius
  # TYPE esp32_temperature_celsius gauge
  esp32_temperature_celsius 25.43
  
  # HELP esp32_humidity_percent Humidity from BME280 in Percent
  # TYPE esp32_humidity_percent gauge
  esp32_humidity_percent 60.12
  
  # HELP esp32_pressure_hectopascals Barometric pressure from BME280 in hPa
  # TYPE esp32_pressure_hectopascals gauge
  esp32_pressure_hectopascals 1013.25
  ```
- 各行はLF（`\n`）で終了する必要がある。末尾にもLFが必要。

## Source
- https://prometheus.io/docs/instrumenting/exposition_formats/
- ESP32 WebServer: https://github.com/espressif/arduino-esp32/tree/master/libraries/WebServer

## Gotchas
- Prometheusのスクレイプ形式は厳格であり、スペースの数や改行コードに注意する。
- Wi-Fiの接続情報（SSID/Password）はハードコードを避けるか、設定用のプレースホルダーを明示する。
- BME280の初期化エラー時は、Exporterとしてもエラー状態（またはBME280が存在しないメトリクスやエラーカウンタ）を示すと親切だが、基本的にはシリアルログを出力しつつサーバーは起動し続ける、またはリトライする構成が望ましい。
</api>
