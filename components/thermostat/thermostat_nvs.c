#include "thermostat_nvs.h"
#include <math.h>
#include "nvs.h"
#include "esp_log.h"

#define NS "thermo"

static const char *TAG = "thermo_nvs";

static void get_c100(nvs_handle_t h, const char *key, float *out)
{
    int32_t v;
    if (nvs_get_i32(h, key, &v) == ESP_OK) {
        *out = v / 100.0f;
    }
}

esp_err_t thermo_nvs_load(thermo_config_t *cfg)
{
    thermo_config_defaults(cfg);

    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READONLY, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return ESP_OK;   /* primo avvio: restano i valori predefiniti */
    }
    if (err != ESP_OK) {
        return err;
    }

    get_c100(h, "comfort", &cfg->comfort_c);
    get_c100(h, "eco", &cfg->eco_c);
    get_c100(h, "manual", &cfg->manual_c);
    get_c100(h, "hyst", &cfg->hysteresis_c);
    uint8_t u8;
    if (nvs_get_u8(h, "mode", &u8) == ESP_OK) {
        cfg->mode = (thermo_mode_t)u8;
    }
    if (nvs_get_u8(h, "enabled", &u8) == ESP_OK) {
        cfg->enabled = (u8 == 1);
    }
    uint32_t u32;
    if (nvs_get_u32(h, "timeout", &u32) == ESP_OK) {
        cfg->sensor_timeout_s = u32;
    }
    nvs_close(h);

    if (thermo_config_sanitize(cfg)) {
        ESP_LOGW(TAG, "valori non validi in NVS, sostituiti con i predefiniti");
    }
    return ESP_OK;
}

esp_err_t thermo_nvs_save(const thermo_config_t *cfg)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
#define TRY(x) do { err = (x); if (err != ESP_OK) goto out; } while (0)
    TRY(nvs_set_i32(h, "comfort", (int32_t)lroundf(cfg->comfort_c * 100.0f)));
    TRY(nvs_set_i32(h, "eco", (int32_t)lroundf(cfg->eco_c * 100.0f)));
    TRY(nvs_set_i32(h, "manual", (int32_t)lroundf(cfg->manual_c * 100.0f)));
    TRY(nvs_set_i32(h, "hyst", (int32_t)lroundf(cfg->hysteresis_c * 100.0f)));
    TRY(nvs_set_u8(h, "mode", (uint8_t)cfg->mode));
    TRY(nvs_set_u8(h, "enabled", cfg->enabled ? 1 : 0));
    TRY(nvs_set_u32(h, "timeout", cfg->sensor_timeout_s));
    TRY(nvs_commit(h));
#undef TRY
out:
    nvs_close(h);
    return err;
}
