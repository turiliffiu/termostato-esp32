#pragma once
#include <stdbool.h>
#include "esp_err.h"

#define AUTH_PASS_MIN 8
#define AUTH_PASS_MAX 64

/* true se in NVS c'è una password amministratore salvata. */
bool auth_store_has(void);

/* true se la password è accettabile: 8-64 caratteri ASCII stampabili. */
bool auth_store_pass_valid(const char *pass);

/* true se la password coincide con quella salvata (false se non ce n'è una). */
bool auth_store_verify(const char *pass);

/* Salva una nuova password (salt casuale + hash). ESP_ERR_INVALID_ARG se non valida. */
esp_err_t auth_store_set(const char *pass);

/* Cancella la password salvata: torna valida quella di config.h. */
esp_err_t auth_store_clear(void);
