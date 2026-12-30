idf_component_register(
    SRCS "feat_tailscale.cpp"
    INCLUDE_DIRS "."
    REQUIRES esp_http_server
    PRIV_REQUIRES lwip esp_netif
)
