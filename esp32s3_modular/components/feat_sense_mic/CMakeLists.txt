idf_component_register(
    SRCS "feat_sense_mic.cpp"
    INCLUDE_DIRS "."
    REQUIRES freertos
    PRIV_REQUIRES esp_driver_i2s esp_driver_gpio
)
