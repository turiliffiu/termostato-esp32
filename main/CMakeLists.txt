idf_component_register(SRCS "main.c"
                       INCLUDE_DIRS "." "../include"
                       REQUIRES driver esp_timer esp_system nvs_flash aht10 display relay thermostat wifi_manager mqtt_ha net_settings web_ui tailscale_mgr)
