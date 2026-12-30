idf_component_register(
    SRCS "main.cpp"
    INCLUDE_DIRS "." "${CMAKE_CURRENT_LIST_DIR}/../../.."  # ../../.. = esp32s3_modular (secrets.example.h)
    PRIV_REQUIRES feat_wifi_multi feat_tailscale feat_metrics_httpd feat_i2c_sensors feat_sense_camera feat_sense_mic feat_lora_x1_rx nvs_flash
)
