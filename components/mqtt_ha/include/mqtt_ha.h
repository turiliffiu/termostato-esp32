// Client MQTT per Home Assistant (discovery, stato, comandi).
// Non blocca mai il chiamante: i comandi arrivano in una coda.
#pragma once
#include <stdbool.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

typedef enum {
    MQTT_CMD_MODE = 0,    /* value: 0 = off, 1 = heat */
    MQTT_CMD_PRESET,      /* value: 0 = comfort, 1 = eco, 2 = manual */
    MQTT_CMD_TARGET,      /* value: gradi C */
} mqtt_ha_cmd_type_t;

typedef struct {
    mqtt_ha_cmd_type_t type;
    float value;
} mqtt_ha_cmd_t;

typedef struct {
    bool temp_valid;      /* false finche' non c'e' mai stata una lettura */
    float temp_c;
    float hum_pct;
    float target_c;
    bool enabled;
    int preset;           /* 0 comfort, 1 eco, 2 manual */
    bool heating;
    bool fault;
    int rssi;
} mqtt_ha_state_t;

esp_err_t mqtt_ha_start(const char *host, int port, const char *user,
                        const char *password, QueueHandle_t cmd_queue);
/* Copia lo stato e sveglia il task di pubblicazione: non blocca. */
void mqtt_ha_publish_state(const mqtt_ha_state_t *s);
bool mqtt_ha_is_connected(void);
