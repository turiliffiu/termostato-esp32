#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    THERMO_MODE_COMFORT = 0,
    THERMO_MODE_ECO = 1,
    THERMO_MODE_MANUAL = 2,
} thermo_mode_t;

typedef struct {
    float comfort_c;            /* default 21.0 */
    float eco_c;                /* default 18.0 */
    float manual_c;             /* target in modalita manuale */
    float hysteresis_c;         /* default 0.5 */
    thermo_mode_t mode;
    bool enabled;
    uint32_t sensor_timeout_s;  /* default 300 */
} thermo_config_t;

typedef struct {
    thermo_config_t cfg;
    bool heating_on;
    bool sensor_fault;
    int64_t last_valid_ms;
} thermostat_t;

void thermo_config_defaults(thermo_config_t *cfg);
/* Riporta ai valori predefiniti quelli fuori range. Ritorna true se ha cambiato qualcosa. */
bool thermo_config_sanitize(thermo_config_t *cfg);

void thermo_init(thermostat_t *t, int64_t now_ms);
float thermo_target(const thermostat_t *t);
/* Un passo di regolazione. Ritorna lo stato richiesto per il relè (true = caldaia ON). */
bool thermo_step(thermostat_t *t, bool temp_valid, float temp_c, int64_t now_ms);
