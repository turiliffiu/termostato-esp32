#pragma once
#include "esp_err.h"
#include "thermostat.h"

/* Carica la configurazione da NVS (valori predefiniti se assente o non valida). */
esp_err_t thermo_nvs_load(thermo_config_t *cfg);
esp_err_t thermo_nvs_save(const thermo_config_t *cfg);
