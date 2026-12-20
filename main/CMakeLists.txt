idf_component_register(SRCS "main.c"
                       INCLUDE_DIRS "."
                       REQUIRES driver esp_timer esp_system nvs_flash aht10 display relay thermostat)
