idf_component_register(
    SRCS "feat_metrics_httpd.cpp"
    INCLUDE_DIRS "."
    REQUIRES esp_http_server freertos
    PRIV_REQUIRES nvs_flash esp_app_format esp_hw_support esp_system heap esp_wifi lwip esp_timer
)
