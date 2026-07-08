# Modularization & Metrics Expansion Walkthrough

WiFi機能、センサー処理、およびPrometheusメトリクス配信処理のモジュール分割と、システム/WiFi詳細メトリクスの追加実装が完了いたしましたわ。
また、Arduinoビルドシステム特有のライブラリ解決エラーへの対策も反映しておりますの。

## Changes Implemented

- **config.h**: ホスト名 `"esp32-room-monitor"` やシリアルデバッグ出力フラグ `DEBUG_SERIAL`、およびデバッグ用出力マクロ（`DEBUG_PRINTLN` 等）を定義。
- **wifi.h / wifi.cpp**: ホスト名設定タイミングの適正化、`WiFi.onEvent()` による切断検知と自動再接続、および `wifi_loop()` でのセーフティネットによる再接続ロジックの実装。
- **sensor.h / sensor.cpp**: BME280 と BH1750 の初期化と読み出し処理を分離。
- **exporter.h / exporter.cpp**: WebServer (Port 80) による `/` および `/metrics` のハンドリング。Prometheusメトリクスへのシステム情報（メモリ詳細、CPU周波数、内蔵温度、接続強度等）の追加。
- **esp32.ino**: 各モジュールの呼び出しのみに整理。また、ビルドエラー回避のため、使用する外部ライブラリを全て先頭で明示的にインクルードしましたわ。

## Verification Plan

1. **書き込みとシリアルログの確認**
   - 変更したスケッチをビルドして書き込み、WiFiの接続とセンサー初期化のログを確認。
   - `config.h` の `DEBUG_SERIAL` を `0` にしてシリアルログが停止することを確認。

2. **メトリクスの確認**
   - `http://esp32-room-monitor.local/metrics` にアクセスし、追加された全メトリクスが正しく返却されることを確認。
