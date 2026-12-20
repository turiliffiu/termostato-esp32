#include "thermostat.h"
#include <math.h>

void thermo_config_defaults(thermo_config_t *c)
{
    c->comfort_c = 21.0f;
    c->eco_c = 18.0f;
    c->manual_c = 21.0f;
    c->hysteresis_c = 0.5f;
    c->mode = THERMO_MODE_COMFORT;
    c->enabled = true;
    c->sensor_timeout_s = 300;
}

static bool in_range(float v, float lo, float hi)
{
    return v >= lo && v <= hi;   /* NaN -> false */
}

bool thermo_config_sanitize(thermo_config_t *c)
{
    thermo_config_t d;
    thermo_config_defaults(&d);
    bool changed = false;

    if (!in_range(c->comfort_c, 15.0f, 30.0f)) { c->comfort_c = d.comfort_c; changed = true; }
    if (!in_range(c->eco_c, 10.0f, 25.0f)) { c->eco_c = d.eco_c; changed = true; }
    if (!in_range(c->manual_c, 5.0f, 30.0f)) { c->manual_c = d.manual_c; changed = true; }
    if (!in_range(c->hysteresis_c, 0.1f, 5.0f)) { c->hysteresis_c = d.hysteresis_c; changed = true; }
    if ((unsigned)c->mode > (unsigned)THERMO_MODE_MANUAL) { c->mode = d.mode; changed = true; }
    if (c->sensor_timeout_s < 60 || c->sensor_timeout_s > 3600) {
        c->sensor_timeout_s = d.sensor_timeout_s;
        changed = true;
    }
    return changed;
}

void thermo_init(thermostat_t *t, int64_t now_ms)
{
    thermo_config_defaults(&t->cfg);
    t->heating_on = false;
    t->sensor_fault = false;
    t->last_valid_ms = now_ms;   /* il timeout parte dall'avvio */
}

float thermo_target(const thermostat_t *t)
{
    switch (t->cfg.mode) {
    case THERMO_MODE_ECO:    return t->cfg.eco_c;
    case THERMO_MODE_MANUAL: return t->cfg.manual_c;
    default:                 return t->cfg.comfort_c;
    }
}

bool thermo_step(thermostat_t *t, bool temp_valid, float temp_c, int64_t now_ms)
{
    bool sample_ok = temp_valid && isfinite(temp_c);

    if (sample_ok) {
        t->last_valid_ms = now_ms;
        t->sensor_fault = false;
    } else if (now_ms - t->last_valid_ms >= (int64_t)t->cfg.sensor_timeout_s * 1000) {
        t->sensor_fault = true;
    }

    if (!t->cfg.enabled || t->sensor_fault) {
        t->heating_on = false;
        return t->heating_on;
    }
    if (!sample_ok) {
        return t->heating_on;   /* lettura mancante: mantiene lo stato fino al timeout */
    }

    float target = thermo_target(t);
    if (!t->heating_on) {
        if (temp_c < target - t->cfg.hysteresis_c) {
            t->heating_on = true;
        }
    } else {
        if (temp_c > target + t->cfg.hysteresis_c) {
            t->heating_on = false;
        }
    }
    return t->heating_on;
}
