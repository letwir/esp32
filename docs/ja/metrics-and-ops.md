# メトリクスと運用

## メトリクス収集

通常のファームウェアメトリクスは `:80/metrics` で公開されます。vmagent は `esp32-exporter` ジョブでこのエンドポイントを 10 秒ごとに scrape します。`x1_mqtt_exporter/vmagent.snippet.yml` のジョブ設定を利用し、vmagent から到達できるデバイスアドレスをターゲットにします。Grafana ダッシュボードは `grafana/esp32_x1_dashboard.json` です。

基本値には稼働時間、空きヒープ、Wi-Fi 接続/RSSI、Tailscale 接続があります。追加グループは次のとおりです。

- メモリ/タスク: 内部ヒープと PSRAM の空き・最小空き・最大ブロック、DMA 空き容量、タスクごとのスタック高水位、任意の総ヒープ。
- システム: リセット理由、CPU 周波数、タスク数、NVS 使用/空き/総エントリ、ビルド情報。
- Wi-Fi 詳細 (`FEAT_METRIC_WIFI_DETAIL=1`): チャネル、帯域幅 MHz、PHY 情報、TX 出力設定値、切断累計。
- 任意のセンサー: BME280 の温度/湿度/気圧、BH1750 照度、チップ温度、Sense カメラ準備状態とマイク RMS、X1 LoRa 準備状態。
- CSI (`FEAT_WIFI_CSI=1`): 準備状態、受信フレーム累計、平均振幅、動きスコア。
- lwIP (`FEAT_LWIP_STATS=1`): protocol/direction 別の packet 数、drop、error。既定無効。

CPU 周波数とタスク数は負荷率ではありません。RunTimeStats に基づく CPU 使用率は公開していません。

## Wi-Fi と CSI

Wi-Fi 詳細は接続中のチャネル、帯域幅、PHY、設定 TX power と切断数を追跡します。未接続中は接続依存の値が欠落または無効値になります。CSI は受信観測のみの受動機能であり、送信・注入を行いません。`FEAT_WIFI_CSI` は既定 `0` ですが、plain 例では `feat_wifi_csi` が CMake にあり、`CONFIG_ESP_WIFI_CSI_ENABLED=y` も維持されているため、マクロを `1` にすれば有効化できます。CSI はレート制限されたサンプル処理で扱います。

## PSRAM、Tailscale、ホスト名

MicroLink MapResponse には PSRAM が必要です。PSRAM 未搭載でも plain 例は基本起動を許容しますが、PSRAM 値は 0 となり MapResponse は利用できません。対象ボードの PSRAM 設定と実装能力を確認してください。

Tailscale 有効時、HTTP は既定で Tailnet アドレスに制限されます。Tailnet Lock は Tailnet 側で管理し、デバイス側の制御も維持します。ビルド時に任意のホスト名を指定する PowerShell 例:

```powershell
$env:TAILSCALE_HOSTNAME_OVERRIDE = "esp32s3-lab"
cd esp32s3_modular\examples\esp32s3_plain
idf.py build
Remove-Item Env:TAILSCALE_HOSTNAME_OVERRIDE
```

ホスト名に認証情報を含めないでください。LoRa は RX 専用で、送信操作を追加・実行しません。

## Grafana

Grafana 9 以降で `grafana/esp32_x1_dashboard.json` をインポートし、Prometheus/VictoriaMetrics データソースを選択します。`esp32-exporter` の instance、gateway ID 等の変数で対象を絞れます。各メトリクスの全名称は [LLM 専用リファレンス](../forLLM/README.md) にあります。
