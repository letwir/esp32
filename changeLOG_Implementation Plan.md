# Implementation Plan - ESP32 BME280 & BH1750 Prometheus Exporter (secrets.h 対応)

本計画は、旦那様の接続されたXIAO ESP32S3（COM6）において、Wi-Fi接続を行い、並列接続された **BME280（I2C: 0x76）** および **BH1750（I2C: 0x23）** のセンサー群から測定値を取得し、Prometheusフォーマットで観測可能なWebサーバー（Exporter）へと拡張するものですわ。
機密情報は `secrets.h` に分離して管理いたします。

## User Review Required

- Wi-Fi接続用のSSIDおよびパスワードは、新規作成する `secrets.h` ファイルに記述いたします。
- 本プログラムのビルドには、Arduinoのライブラリマネージャー等から以下のライブラリを追加でインストールしていただく必要がございますわ。
  - **Adafruit BME280 Library** (by Adafruit)
  - **BH1750** (by Christopher Laws)

## Proposed Changes

### ESP32 Firmware

#### secrets.h
Wi-FiのSSIDおよびパスワード、将来の拡張用のプレースホルダーを定義するヘッダーファイルを作成しますわ。

#### esp32.ino
`secrets.h` をインクルードし、Wi-Fi接続、BME280とBH1750の初期化・測定、およびWebサーバー機能を統合したスケッチを作成いたします。
- **メトリクス定義**:
  - `esp32_temperature_celsius` (gauge): 温度 (°C)
  - `esp32_humidity_percent` (gauge): 湿度 (%)
  - `esp32_pressure_hectopascals` (gauge): 気圧 (hPa)
  - `esp32_illuminance_lux` (gauge): 照度 (Lux)
