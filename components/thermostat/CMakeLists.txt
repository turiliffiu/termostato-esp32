idf_component_register(SRCS "thermostat.c" "thermostat_nvs.c"
                       INCLUDE_DIRS "include"
                       REQUIRES nvs_flash)
