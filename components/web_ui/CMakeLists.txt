idf_component_register(
    SRCS "web_ui.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_common thermostat net_settings
    PRIV_REQUIRES esp_http_server esp_timer esp_system mbedtls json auth_store tailscale_mgr
    EMBED_TXTFILES "index.html" "settings.html" "network.html" "password.html" "tailscale.html"
)
