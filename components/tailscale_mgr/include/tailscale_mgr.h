#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

/* Gestore Tailscale (MicroLink). Indipendente da controllo, relè, MQTT e web:
 * se non parte o si blocca, il termostato continua a regolare.
 * Le modifiche hanno effetto al riavvio. */

#define TS_HOST_MAX 32
#define TS_KEY_MAX  95

typedef struct {
    bool enabled;
    char hostname[TS_HOST_MAX + 1];
    bool has_key;               /* chiave in NVS, in attesa del primo ingresso */
} tailscale_cfg_t;

typedef struct {
    int         state;          /* microlink_state_t, -1 = non avviato */
    const char *state_name;
    char        vpn_ip[16];     /* vuoto se non connesso */
} tailscale_status_t;

bool tailscale_mgr_hostname_valid(const char *h);
bool tailscale_mgr_key_valid(const char *k);

/* Legge le impostazioni salvate (la chiave non viene mai restituita). */
esp_err_t tailscale_mgr_get(tailscale_cfg_t *out);

/* authkey: NULL = invariata, "" = rimuovi, altrimenti nuova chiave. */
esp_err_t tailscale_mgr_set(bool enabled, const char *hostname, const char *authkey);

/* Al prossimo avvio MicroLink dimentica il nodo (chiavi e peer) e la chiave. */
esp_err_t tailscale_mgr_forget_node(void);

void tailscale_mgr_status(tailscale_status_t *st);

/* Se host e' un indirizzo della tailnet (100.64.0.0/10) e Tailscale e' connesso, apre e chiude
 * subito una connessione TCP verso host:port con l'API di MicroLink: serve a far creare la
 * sessione WireGuard con quel nodo, che i socket normali (come quelli del client MQTT) non
 * attivano. Blocca fino a ~12 s: chiamare da un task dedicato. true = connessione riuscita. */
bool tailscale_mgr_prime_peer(const char *host, int port);

/* URL di login interattivo (solo se stato = login_richiesto). E' una credenziale. */
esp_err_t tailscale_mgr_login_url(char *buf, size_t len);

/* Da chiamare dopo nvs_flash_init(). Crea il task solo se abilitato. */
void tailscale_mgr_start(void);
