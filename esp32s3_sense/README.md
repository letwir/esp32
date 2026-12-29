# XIAO ESP32-S3 Sense

Arduino IDE で Espressif の Arduino ESP32 3.x、XIAO_ESP32S3、OPI PSRAM、
USB CDC On Boot Enabled を選んで書き込みます。Sense 拡張基板とカメラを装着してください。

## USB で試す

シリアルモニターを 115200 baud で開きます。2 秒ごとに稼働時間、マイクの相対 RMS、
JPEG サイズ、空きヒープが出ます。JPEG サイズが 0 のときは画像を取得できていません。
音量は 250 ms ごとに 20 ms 分を測った比率です。dB SPL への換算には校正が必要です。

## LAN で試す

既存の親フォルダの `secrets.h` を参照するには、このフォルダで Arduino CLI を使います。

```powershell
$parent = (Resolve-Path ..).Path.Replace('\', '/')
$board = 'esp32:esp32:XIAO_ESP32S3:PSRAM=opi,CDCOnBoot=default'
$build = Join-Path $env:TEMP 'xiao-sense-build'
$flags = 'compiler.cpp.extra_flags=-DSENSE_PARENT_WIFI -I"{0}"' -f $parent
arduino-cli compile --fqbn $board --build-path $build --build-property $flags .
if ($LASTEXITCODE -eq 0) {
    arduino-cli upload --fqbn $board --input-dir $build --port COM8 .
}
```

Arduino IDE からビルドする場合は、このフォルダのローカル用 `secrets.h` も使えます。
`WIFI_SSID` が空の場合は USB の計測のみ動きます。接続できたら、シリアルに出る IP で
次のパスにアクセスします。

- `/metrics` は既存の BME/BH1750 スケッチと同じ Prometheus の pull 方式です。
- `/snapshot.jpg` は QVGA の JPEG 画像 1 枚を返します。

HTTP は認証なしです。信頼できる LAN 内で使ってください。温湿度・気圧・照度には
外付けセンサーが必要です。microSD は [Seeed のカメラガイド](https://wiki.seeedstudio.com/xiao_esp32s3_camera_usage/) と
[マイクガイド](https://wiki.seeedstudio.com/xiao_esp32s3_sense_mic/) の保存サンプルで試せます。
