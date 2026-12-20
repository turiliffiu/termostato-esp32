idf_component_register(
    SRCS "web_ui.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_common thermostat
    PRIV_REQUIRES esp_http_server esp_timer mbedtls json
    EMBED_TXTFILES "index.html" "settings.html"
)
