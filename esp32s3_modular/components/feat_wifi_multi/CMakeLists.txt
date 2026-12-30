idf_component_register(
    SRCS "feat_wifi_multi.cpp"
    INCLUDE_DIRS "."
    REQUIRES freertos
    PRIV_REQUIRES esp_wifi esp_netif esp_event lwip
)
