# ESP32 WiFi & Sensor Exporter Modularization Plan (Revised with Build Fix)

WiFi接続処理・再接続ロジックをモジュール化し、センサー処理やPrometheusエクスポーター機能も分割してメインスケッチをシンプルにしますわ。
また、ホストネーム設定やデバッグ用シリアル出力の設定を外部設定ファイル `config.h` に切り出し、再利用性とメンテナンス性を向上させますの。
さらに、ご指定のシステム・WiFi接続情報に加え、ESP32チップ内部のリソース（CPU周波数、メモリ詳細、内蔵ダイ温度）をメトリクスに追加いたしますわ。
Webサーバーモジュールの名称は、Prometheusメトリクス配信に特化しているため `exporter.h`/`exporter.cpp` といたしますわ。

## User Review Required

> [!WARNING]
> **Arduino IDEのビルドエラー対策**
> Arduino IDE/CLIのビルドシステム（プリプロセッサ）は、メインの `.ino` ファイルに直接インクルードされていないライブラリを適切に検索・検出できない仕様になっておりますわ。
> そのため、無関係な他アーキテクチャ用の `WiFi.h` を誤読してコンパイルエラーが発生する場合がございますの。
> これを回避するため、メインの `esp32.ino` の先頭で明示的に `<WiFi.h>`, `<WebServer.h>`, `<Wire.h>`, `<Adafruit_BME280.h>`, `<BH1750.h>` をインクルードする設計にいたしますわ。

## Proposed Changes

### 0. 共通設定モジュール (config.h)
- `WIFI_HOSTNAME`: Wi-Fi接続時のホストネーム。
- `DEBUG_SERIAL`: シリアルデバッグ出力の有効/無効フラグ。
- デバッグ出力マクロ: `DEBUG_PRINT`, `DEBUG_PRINTLN`, `DEBUG_PRINTF`。

### 1. WiFi モジュール (wifi.h / wifi.cpp)
- `WiFi.onEvent()` を用いて `ARDUINO_EVENT_WIFI_STA_DISCONNECTED` を監視し、自動再接続。
- ホストネームは `WiFi.begin` の前に設定。

### 2. センサーモジュール (sensor.h / sensor.cpp)
- BME280 と BH1750 の初期化および測定処理を隠蔽。

### 3. エクスポーターモジュール (exporter.h / exporter.cpp)
- `/` と `/metrics` エンドポイントの実装。
- 追加メトリクス: WiFi接続情報、Uptime、メモリ（総量、空き、最小空き、最大割当可能）、CPU動作周波数、チップ内蔵温度。

### 4. メインスケッチ (esp32.ino)
- 初期化およびループ処理を呼び出すだけに整理。
