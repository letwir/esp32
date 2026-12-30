cmake_minimum_required(VERSION 3.16)
# ESP32-S3 + BME280 + BH1750 (I2C) + internal chip temp + Wi-Fi + Tailscale + metrics on :80
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../components")
# Build only the components this example needs (unused feat_* components are never compiled).
set(COMPONENTS main feat_wifi_multi feat_tailscale feat_metrics_httpd feat_i2c_sensors)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(esp32s3_bme_bh1750)
