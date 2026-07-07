# Walkthrough - ESP32 BME280 & BH1750 Prometheus Exporter

旦那様、無事にプログラムの実装が完了いたしましたわ。
行われた変更の要約および今後の動作手順についてご案内いたします。

## Changes Made

### ESP32 Firmware

- **secrets.h**:
  - Wi-Fi接続用のSSID/Password、および将来用のAPIキー定義を外部ヘッダーファイルとして分離し、ソース管理を安全に行えるようにいたしましたわ。
- **esp32.ino**:
  - Wi-Fiへの接続とIPアドレスのシリアル出力ロジックを実装。
  - ポート `80` で動作するWebサーバーを立ち上げ、`/metrics` エンドポイントでPrometheusが要求するテキスト形式を出力します。
  - 並列接続された **BME280 (0x76)** および **BH1750 (0x23)** からデータを毎リクエスト時にリアルタイムで取得する設計といたしました。
  - HTMLによるステータス画面（`/`）も提供しておりますわ。

---

## Verification & Usage Instructions

### 1. ライブラリの準備
ビルド前に、Arduino IDE の「ライブラリマネージャー」等で以下のライブラリをインストールしてくださいませ。
- **Adafruit BME280 Library** (by Adafruit)
- **BH1750** (by Christopher Laws)

### 2. シークレットの設定
`secrets.h` のプレースホルダー部分を、旦那様のご環境に合わせて設定してください。

### 3. 書き込みと動作確認
1. Arduino IDE等で `esp32.ino` を開き、COM6上の **XIAO ESP32S3** に書き込みを行います。
2. 書き込み後、シリアルモニターを **115200bps** で開き、Wi-Fiの接続成功とIPアドレスが表示されることをご確認くださいませ。
3. 同一Wi-Fiネットワーク内のブラウザやターミナル（curl）から以下のアドレスにアクセスし、応答が返ることを確認します。
   - ステータス画面: `http://<ESP32_IP>/`
   - メトリクス（Prometheus）: `http://<ESP32_IP>/metrics`
