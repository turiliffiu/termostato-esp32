#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define WEB_UI_DEFAULT_PORT 8080

typedef struct {
    float temp_c;
    float hum_pct;
    float target_c;
    char mode[12];
    bool relay_on;
    bool sensor_fault;
    bool wifi_ok;
    bool mqtt_ok;
    int rssi;
    char ip[16];
    uint32_t uptime_s;
} web_status_t;

/* Riempie lo stato corrente. Chiamata dal task del server web. */
typedef void (*web_status_cb_t)(web_status_t *out);

/* Avvia il server. Rifiuta password amministratore assente o più corta di 8 caratteri. */
esp_err_t web_ui_start(uint16_t port, const char *admin_password, web_status_cb_t status_cb);
