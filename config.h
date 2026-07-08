#ifndef CONFIG_H
#define CONFIG_H

// Wi-Fi ホストネーム設定
#define WIFI_HOSTNAME "esp32-room-monitor"

// シリアルデバッグ出力の設定 (1: 有効, 0: 無効)
#define DEBUG_SERIAL 1

// デバッグ用出力マクロ
#if DEBUG_SERIAL
  #define DEBUG_PRINT(x)     Serial.print(x)
  #define DEBUG_PRINTLN(x)   Serial.println(x)
  #define DEBUG_PRINTF(...)  Serial.printf(__VA_ARGS__)
#else
  #define DEBUG_PRINT(x)
  #define DEBUG_PRINTLN(x)
  #define DEBUG_PRINTF(...)
#endif

#endif // CONFIG_H
