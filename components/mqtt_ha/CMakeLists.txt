idf_component_register(SRCS "mqtt_ha.c"
                       INCLUDE_DIRS "include"
                       REQUIRES esp_common freertos
                       PRIV_REQUIRES mqtt json esp_timer)
