idf_component_register(
    SRCS "feat_i2c_sensors.cpp"
    INCLUDE_DIRS "."
    REQUIRES esp_driver_i2c esp_driver_tsens
    PRIV_REQUIRES freertos esp_timer
)
