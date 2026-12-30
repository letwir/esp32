idf_component_register(
    SRCS "main.cpp"
    INCLUDE_DIRS "." "${CMAKE_CURRENT_LIST_DIR}/../../.."  # ../../.. = esp32s3_modular (secrets.example.h)
    PRIV_REQUIRES feat_wifi_multi feat_wifi_csi feat_tailscale feat_metrics_httpd feat_i2c_sensors nvs_flash
)

if(DEFINED ENV{TAILSCALE_HOSTNAME_OVERRIDE} AND NOT "$ENV{TAILSCALE_HOSTNAME_OVERRIDE}" STREQUAL "")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE TAILSCALE_HOSTNAME_OVERRIDE="$ENV{TAILSCALE_HOSTNAME_OVERRIDE}")
endif()
