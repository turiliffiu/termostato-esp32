idf_component_register(
    SRCS "web_ui.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_common
    PRIV_REQUIRES esp_http_server esp_timer mbedtls
    EMBED_TXTFILES "index.html"
)
