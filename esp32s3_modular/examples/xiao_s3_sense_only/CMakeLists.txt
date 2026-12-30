cmake_minimum_required(VERSION 3.16)
# XIAO ESP32-S3 Sense standalone: Wi-Fi + Tailscale + Camera + Mic + metrics on :80
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../components")
# Build only the components this example needs (unused feat_* components are never compiled).
set(COMPONENTS main feat_wifi_multi feat_tailscale feat_metrics_httpd feat_i2c_sensors feat_sense_camera feat_sense_mic)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(xiao_s3_sense_only)
