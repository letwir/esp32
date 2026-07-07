<target id="prometheus-exporter-implementation">
## Why
WiFi接続を行い、Prometheusが要求するフォーマットでBME280およびBH1750の測定値を返すWebサーバーをESP32上に構築するため。

## How
1. **WiFi接続処理の追加**:
   - `WiFi.h` をインクルードし、`WiFi.begin(ssid, password)` で接続試行。
   - 接続完了までシリアルにドットを表示し、接続完了後に割り当てられたIPアドレスを表示する。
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
