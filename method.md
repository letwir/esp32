<target id="prometheus-exporter-implementation">
## Why
WiFi接続を行い、Prometheusが要求するフォーマットでBME280およびBH1750の測定値を返すWebサーバーをESP32上に構築するため。

## How
1. **WiFi接続処理と診断・再接続**:
   - `WiFi.h` をインクルードし、`WiFi.begin(ssid, password)` で接続試行。
   - ループで `WiFi.status()` をチェック。状態が変わるごとに詳細（WL_NO_SSID_AVAIL, WL_CONNECT_FAILED など）をシリアルに出力。
   - 30秒のタイムアウトを設け、タイムアウト時は接続をキャンセルし、オフライン状態で起動処理を続行する。
   - **自動再接続ハンドリング**: `WiFi.onEvent()` を用いて、`ARDUINO_EVENT_WIFI_STA_DISCONNECTED` イベントが発生した際に自動的に `WiFi.begin()` を呼び出し、接続の再確立を図る。

2. **WebServerおよびセンサーのセットアップ**:
   - BME280 (`0x76`) と BH1750 (`0x23`) を初期化。
   - `WebServer server(80);` を定義。
   - `server.on("/", handleRoot)` および `server.on("/metrics", handleMetrics)` を登録。
   - `server.begin()` を呼び出し、`loop()` 内で `server.handleClient()` を毎ループ実行する。
3. **Metrics生成処理 (`handleMetrics`)**:
   - BME280から温度、湿度、気圧を読み取り、BH1750から照度（Lux）を読み取る。
   - `String` 型を用いてPrometheusフォーマットの文字列を組み立てる。
   - `server.send(200, "text/plain", metricsContent)` を使って応答を返却する。
</target>
