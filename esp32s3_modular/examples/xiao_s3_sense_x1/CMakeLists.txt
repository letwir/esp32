cmake_minimum_required(VERSION 3.16)
# XIAO ESP32-S3 Sense + Wio-SX1262: :80 Sense + memory metrics, :9102 X1 LoRa RX
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../components")
# Build only the components this example needs (unused feat_* components are never compiled).
set(COMPONENTS main feat_wifi_multi feat_tailscale feat_metrics_httpd feat_i2c_sensors feat_sense_camera feat_sense_mic feat_lora_x1_rx)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(xiao_s3_sense_x1)
