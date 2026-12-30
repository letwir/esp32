idf_component_register(
    SRCS "feat_sense_camera.cpp"
    INCLUDE_DIRS "."
    REQUIRES esp_http_server
    PRIV_REQUIRES esp_driver_gpio esp_driver_ledc
)
