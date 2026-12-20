#pragma once
#include "driver/i2c_master.h"
#include "esp_err.h"

typedef struct {
    i2c_master_dev_handle_t dev;
} aht10_t;

esp_err_t aht10_init(i2c_master_bus_handle_t bus, aht10_t *out);
esp_err_t aht10_read(aht10_t *s, float *temp_c, float *hum_pct);
