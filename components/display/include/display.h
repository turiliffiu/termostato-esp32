#pragma once
#include <stdbool.h>
#include "driver/i2c_master.h"
#include "esp_err.h"

typedef struct {
    float temp_c;
    float hum_pct;
    float target_c;
    const char *mode;   /* "COMFORT", "ECO", "MANUAL" */
    bool relay_on;
    bool wifi_ok;
    bool mqtt_ok;
    bool sensor_fault;
} display_data_t;

esp_err_t display_init(i2c_master_bus_handle_t bus);
bool display_update(const display_data_t *d);
