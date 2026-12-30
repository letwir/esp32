# ESP32 / SenseCAP X1 ドキュメント

ESP32-S3 のファームウェア、Prometheus メトリクス、Grafana 運用を説明します。**新規ビルド・導入の主経路およびファームウェアの入口は `esp32s3_modular/`（ESP-IDF v5.5.x）です。** コンポーネントを組み合わせ、用途に合う example を選択してください。

## 🔒 セキュリティ / push 前の履歴チェック

このリポジトリでは、サンプルファイルやログに Wi-Fi パスワード、自宅の SSID、Tailscale 認証キー、プライベート IP が紛れ込みがちです。自分も一度やらかしたからこそ強く警告します。**`git push` または fork の公開前には必ず**、作業ツリーだけでなく Git のコミット履歴も遡って監査し、機密情報を除去してください。最新ファイルから消すだけでは不十分です。

## クイックスタート

Windows PowerShell の ESP-IDF v5.5.7 環境、ESP32-S3 ボード、USB シリアル接続を用意します。例として plain 構成をビルド・書き込みするには:

```powershell
cd esp32s3_modular\examples\esp32s3_plain
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash monitor
```

`COMx` は実際のポート名に置き換えます。機能選択は `main/app_config.h`、ボード設定は `sdkconfig.defaults` を確認してください。CSI は初期状態で無効です。

## 主経路と監視

`esp32s3_modular/` には Wi-Fi、Tailscale、Sense カメラ/マイク、LoRa RX、I²C センサー、Wi-Fi CSI、HTTP metrics の再利用可能な components と複数の examples があります。`esp32s3_plain` から始めてください。Prometheus endpoint は `:80/metrics`、vmagent の scrape 設定例は `x1_mqtt_exporter/vmagent.snippet.yml`、Grafana dashboard は `grafana/esp32_x1_dashboard.json` です。詳細は [ファームウェア README](../../esp32s3_modular/README.md) と [メトリクス・運用](metrics-and-ops.md) を参照してください。

## Legacy / Archive — 新規導入には非推奨

root の Arduino IDE sketch (`*.ino`, `config.h`) と旧単機能ディレクトリ `esp32s3_sense/`、`esp32s3_x1_lora_exporter/`、`esp32s3_x1_tailscale/` は参照・互換性用です。新規導入では使用せず、`esp32s3_modular/` を利用してください。

## 読み進める

- [アーキテクチャと機能構成](architecture.md)
- [メトリクスと運用](metrics-and-ops.md)
- [英語ドキュメント](../en/README.md)
- [LLM 専用の簡潔なリファレンス](../forLLM/README.md)
- [ファームウェア詳細](../../esp32s3_modular/README.md)
