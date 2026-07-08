# Modularization & Metrics Expansion Walkthrough (Resolved with .ino Splitting)

WiFi機能、センサー処理、およびPrometheusメトリクス配信処理のモジュール分割と、システム/WiFi詳細メトリクスの追加実装が完了いたしましたわ。
Arduinoのプリプロセッサに起因するライブラリ競合エラーを完全に防ぐため、サブモジュールを `.ino` ファイルとして分割しておりますの。

## Changes Implemented

- **config.h**: ホスト名 `"esp32-room-monitor"` やシリアルデバッグ出力フラグ `DEBUG_SERIAL`、およびデバッグ用出力マクロ（`DEBUG_PRINTLN` 等）を定義。
- **wifi.ino**: ホスト名設定タイミングの適正化、`WiFi.onEvent()` による切断検知と自動再接続、および `wifi_loop()` でのセーフティネットによる再接続ロジックの実装。
- **sensor.ino**: BME280 と BH1750 の初期化と読み出し処理を分離。
- **exporter.ino**: WebServer (Port 80) による `/` および `/metrics` のハンドリング。Prometheusメトリクスへのシステム情報（メモリ詳細、CPU周波数、内蔵温度、接続強度等）の追加。
- **esp32.ino**: 各サブモジュールの関数を直接呼び出すだけのクリーンなエントリーポイントへ整理。ビルドに必要な各種ライブラリを明示的に先頭でインクルードしていますの。
- **削除ファイル**: `wifi.h`, `wifi.cpp`, `sensor.h`, `sensor.cpp`, `exporter.h`, `exporter.cpp` を削除し、依存関係の競合を完全に排除しましたわ。

## Verification Plan

1. **書き込みとシリアルログの確認**
   - 変更したスケッチをビルドして書き込み、WiFiの接続とセンサー初期化のログを確認。
   - `config.h` の `DEBUG_SERIAL` を `0` にしてシリアルログが停止することを確認。

2. **メトリクスの確認**
   - `http://esp32-room-monitor.local/metrics` にアクセスし、追加された全メトリクスが正しく返却されることを確認。
