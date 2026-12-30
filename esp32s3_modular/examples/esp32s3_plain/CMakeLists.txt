cmake_minimum_required(VERSION 3.16)
# Plain ESP32-S3: Wi-Fi + Tailscale + 8 memory/stack metrics on :80
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../components")
# Build only the components this example needs (unused feat_* components are never compiled).
set(COMPONENTS main feat_wifi_multi feat_wifi_csi feat_tailscale feat_metrics_httpd feat_i2c_sensors)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(esp32s3_plain)
