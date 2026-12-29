idf_component_register(
    SRCS "main.cpp" "sx1262_rx.cpp" "meshtastic_lora_decoder.cpp"
    INCLUDE_DIRS "."
    PRIV_REQUIRES nvs_flash esp_wifi esp_netif esp_event esp_http_server
                  esp_timer esp_hw_support driver esp_driver_spi esp_driver_gpio
                  esp_driver_i2s mbedtls lwip heap
)
