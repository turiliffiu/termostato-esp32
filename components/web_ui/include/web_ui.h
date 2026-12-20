#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "thermostat.h"
#include "net_settings.h"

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
/* Copia la configurazione attuale del termostato. Chiamata dal task del server web. */
typedef void (*web_cfg_get_cb_t)(thermo_config_t *out);
/* Accoda una nuova configurazione (già controllata). false = non accettata, riprovare. */
typedef bool (*web_cfg_set_cb_t)(const thermo_config_t *cfg);

esp_err_t web_ui_start(uint16_t port, const char *admin_password, web_status_cb_t status_cb,
                       web_cfg_get_cb_t cfg_get_cb, web_cfg_set_cb_t cfg_set_cb);

/* Impostazioni di rete in uso (copiate): da chiamare prima di web_ui_start. */
void web_ui_set_net(const net_settings_t *active, bool from_nvs);
