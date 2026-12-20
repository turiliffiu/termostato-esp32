#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define NETCFG_SSID_MAX 32
#define NETCFG_PASS_MAX 64
#define NETCFG_HOST_MAX 63
#define NETCFG_USER_MAX 32

typedef struct {
    char wifi_ssid[NETCFG_SSID_MAX + 1];
    char wifi_pass[NETCFG_PASS_MAX + 1];
    char mqtt_host[NETCFG_HOST_MAX + 1];
    uint16_t mqtt_port;
    char mqtt_user[NETCFG_USER_MAX + 1];
    char mqtt_pass[NETCFG_PASS_MAX + 1];
} net_settings_t;

/* Carica le impostazioni di rete. Se l'utente le ha salvate in NVS e sono valide
 * usa quelle (ritorna true), altrimenti copia i valori iniziali (config.h) e ritorna false. */
bool net_settings_load(net_settings_t *out, const net_settings_t *defaults);

/* Salva in NVS (rifiuta valori non validi con ESP_ERR_INVALID_ARG). */
esp_err_t net_settings_save(const net_settings_t *s);

/* Cancella quanto salvato: al prossimo avvio si tornano a usare i valori di config.h. */
esp_err_t net_settings_clear(void);

/* Controlla stringhe terminate, SSID 1-32, password WiFi 8-64, host non vuoto, porta != 0. */
bool net_settings_valid(const net_settings_t *s);
