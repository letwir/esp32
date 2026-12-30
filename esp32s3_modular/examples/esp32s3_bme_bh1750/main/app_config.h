#ifndef APP_CONFIG_H
#define APP_CONFIG_H
// Feature switches for example 'esp32s3_bme_bh1750': ESP32-S3 + BME280 + BH1750 (I2C) + chip temp + Wi-Fi + Tailscale + metrics on :80.
#define FEAT_TAILSCALE 1
#define FEAT_CAMERA 0
#define FEAT_MIC 0
#define FEAT_LORA_X1_RX 0
#define FEAT_BME280 1
#define FEAT_BH1750 1
#define FEAT_CHIP_TEMP 1
#define FEAT_METRIC_HEAP_TOTAL 1
#define FEAT_METRIC_RESET_REASON 1
#define FEAT_METRIC_CPU_FREQ 1
#define FEAT_METRIC_TASKS_COUNT 1
#define FEAT_METRIC_NVS_STATS 1
#define FEAT_METRIC_BUILD_INFO 1
#define FEAT_METRIC_WIFI_DETAIL 1
#define FEAT_LWIP_STATS 0
#define FEAT_WIFI_CSI 0

#define I2C_SDA_PIN 5
#define I2C_SCL_PIN 6
#define BME280_I2C_ADDR 0x76
#define BH1750_I2C_ADDR 0x23
#endif
