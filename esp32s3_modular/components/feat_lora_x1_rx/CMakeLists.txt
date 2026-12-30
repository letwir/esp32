idf_component_register(
    SRCS "feat_lora_x1_rx.cpp" "sx1262_rx.cpp" "meshtastic_lora_decoder.cpp"
    INCLUDE_DIRS "."
    REQUIRES esp_http_server freertos
    PRIV_REQUIRES driver esp_driver_spi esp_driver_gpio esp_timer esp_rom mbedtls heap
)
