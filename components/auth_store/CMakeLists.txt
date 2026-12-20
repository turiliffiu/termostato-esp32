idf_component_register(
    SRCS "auth_store.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_common
    PRIV_REQUIRES nvs_flash mbedtls esp_hw_support
)
