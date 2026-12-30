#ifndef APP_CONFIG_H
#define APP_CONFIG_H
// Feature switches for example 'xiao_s3_sense_x1': XIAO ESP32-S3 Sense + Wio-SX1262: :80 Sense + memory metrics, :9102 X1 LoRa RX.
#define FEAT_TAILSCALE 1
#define FEAT_CAMERA 1
#define FEAT_MIC 1
#define FEAT_LORA_X1_RX 1
#define FEAT_BME280 0
#define FEAT_BH1750 0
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
#endif
