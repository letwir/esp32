idf_component_register(
    SRCS "feat_wifi_csi.cpp"
    INCLUDE_DIRS "."
    PRIV_REQUIRES esp_wifi esp_timer freertos
)
