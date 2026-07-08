# ESP32 WiFi & Sensor Exporter Modularization Plan (Revised to .ino splitting)

Arduinoビルドシステムにおけるライブラリ衝突問題を完全に解決するため、C++クラス/モジュールではなく、Arduino本来のサブスケッチ機能（`.ino` ファイル分割）を利用しますわ。

Arduino IDE/CLI は、ビルド時に同一ディレクトリ内のすべての `.ino` ファイルを自動的にマージして1つの大きな cpp ファイルとしてコンパイルしますの。これにより、ライブラリのインクルードパス競合が原理的に発生しなくなり、前方宣言やヘッダーファイル（`.h`）の管理も不要になりますわ！

もちろん、旦那様が「他のプロジェクトで再利用したい」ときには、`wifi.ino` と `config.h` をそのまま他のプロジェクトフォルダにコピーするだけで動作しますので、使い回しやすさは全く損なわれませんの。

## Proposed Changes

### [DELETE] ヘッダーファイル群の削除
前方宣言やインクルード競合の元となっていたヘッダーファイルを削除いたしますの。
- `wifi.h` (削除)
- `sensor.h` (削除)
- `exporter.h` (削除)

### 0. 共通設定ファイル ([config.h](file:///a:/Users/letwir/repo/esp32/config.h))
- そのまま維持しますわ（ホスト名やデバッグフラグの定義）。

### 1. WiFi モジュール ([NEW] [wifi.ino](file:///a:/Users/letwir/repo/esp32/wifi.ino))
- 既存の `wifi.cpp` を `.ino` 用に簡略化しますわ。
- メインファイルとマージされるため、`WiFi.h` のインクルードパス競合が起こりませんの。

### 2. センサーモジュール ([NEW] [sensor.ino](file:///a:/Users/letwir/repo/esp32/sensor.ino))
- 既存の `sensor.cpp` からヘッダーを整理しますわ。

### 3. エクスポーターモジュール ([NEW] [exporter.ino](file:///a:/Users/letwir/repo/esp32/exporter.ino))
- 既存 of `exporter.cpp` からヘッダーを整理しますわ。

### 4. メインスケッチ ([MODIFY] [esp32.ino](file:///a:/Users/letwir/repo/esp32/esp32.ino))
- メイン側で必要なインクルードを記述するだけで、他のサブファイルに書かれた関数（`wifi_init()` など）をヘッダーのインクルードなしで直接呼べるようになりますわ。
