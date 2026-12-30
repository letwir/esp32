# アーキテクチャ

## 現行のファームウェア

`esp32s3_modular/` は ESP-IDF v5.5.7 のコンポーネント構成です。各サンプルのトップレベル `CMakeLists.txt` が必要なコンポーネントだけを選びます。

- `feat_wifi_multi`: Wi-Fi STA、複数 SSID の切り替え、再接続、時刻同期フック。
- `feat_tailscale`: MicroLink の起動・再バインドと Tailnet アドレスによる HTTP 制限。
- `feat_sense_camera` / `feat_sense_mic`: XIAO S3 Sense のカメラ / PDM マイク。
- `feat_lora_x1_rx`: X1 / SX1262 の LoRa 受信とメトリクス。送信機能はありません。
- `feat_i2c_sensors`: BME280、BH1750、内蔵チップ温度。
- `feat_wifi_csi`: 受信した Wi-Fi CSI の受動的な計測。
- `feat_metrics_httpd`: Prometheus 形式の HTTP メトリクス。

4 つの例は `esp32s3_plain`、`esp32s3_bme_bh1750`、`xiao_s3_sense_only`、`xiao_s3_sense_x1` です。機能マクロは各 `examples/<name>/main/app_config.h` にあります。

## 機能スイッチ

全例で既定 ON: `FEAT_CHIP_TEMP=1`、`FEAT_METRIC_HEAP_TOTAL=1`、`FEAT_METRIC_RESET_REASON=1`、`FEAT_METRIC_CPU_FREQ=1`、`FEAT_METRIC_TASKS_COUNT=1`、`FEAT_METRIC_NVS_STATS=1`、`FEAT_METRIC_BUILD_INFO=1`、`FEAT_METRIC_WIFI_DETAIL=1`。既定 OFF: `FEAT_LWIP_STATS=0`（`CONFIG_LWIP_STATS` も無効）、`FEAT_WIFI_CSI=0`。カメラ、マイク、LoRa、環境センサー、Tailscale の各スイッチは例ごとに異なります。

plain 例では `feat_wifi_csi` が CMake の依存に含まれ、`sdkconfig.defaults` に `CONFIG_ESP_WIFI_CSI_ENABLED=y` が設定されています。`FEAT_WIFI_CSI` を `1` にすると有効化できる準備済み構成です。

## メモリとネットワーク境界

plain 例は Octal PSRAM を使う設定ですが、`CONFIG_SPIRAM_IGNORE_NOTFOUND=y` により PSRAM がないボードでも基本起動を許容します。PSRAM がない場合は PSRAM メトリクスが 0 になり、カメラ等の PSRAM 依存処理に制約があります。MicroLink の MapResponse には PSRAM が必要で、未搭載時は利用できません。

Tailscale を有効にした構成では、HTTP は既定でソケットのローカルアドレスが Tailscale アドレスに一致する場合に限り応答します。Tailnet Lock は Tailnet 側の保護策として別途管理します。LoRa コンポーネントは RX 専用です。
