#include "tailscale_mgr.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "sdkconfig.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "microlink.h"
#include "nvs.h"

static const char *TAG = "tailscale";

#define NVS_NS       "tscfg"
#define DEFAULT_HOST "termostato"

/* Dopo il primo ingresso la chiave viene tolta dalla memoria permanente:
 * MicroLink conserva da solo la chiave del nodo (da verificare su scheda). */
#define ERASE_KEY_AFTER_JOIN 1

static microlink_t *volatile s_ml = NULL;
static char s_key[TS_KEY_MAX + 1];
static char s_host[TS_HOST_MAX + 1];
static bool s_key_in_nvs = false;

static const char *state_name(int s)
{
    switch ((microlink_state_t)s) {
    case ML_STATE_IDLE:         return "inattivo";
    case ML_STATE_WIFI_WAIT:    return "attesa_wifi";
    case ML_STATE_CONNECTING:   return "connessione";
    case ML_STATE_REGISTERING:  return "registrazione";
    case ML_STATE_CONNECTED:    return "connesso";
    case ML_STATE_RECONNECTING: return "riconnessione";
    case ML_STATE_ERROR:        return "errore";
    case ML_STATE_AUTH_FAILED:  return "chiave_rifiutata";
    case ML_STATE_NEEDS_LOGIN:  return "login_richiesto";
    default:                    return "sconosciuto";
    }
}

bool tailscale_mgr_hostname_valid(const char *h)
{
    if (!h) return false;
    size_t n = strlen(h);
    if (n < 1 || n > TS_HOST_MAX) return false;
    if (h[0] == '-' || h[n - 1] == '-') return false;
    for (size_t i = 0; i < n; i++) {
        char c = h[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
    }
    return true;
}

bool tailscale_mgr_key_valid(const char *k)
{
    if (!k) return false;
    size_t n = strlen(k);
    if (n < 20 || n > TS_KEY_MAX) return false;
    if (strncmp(k, "tskey-", 6) != 0) return false;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)k[i];
        if (!(isalnum(c) || c == '-' || c == '_')) return false;
    }
    return true;
}

/* key/forget possono essere NULL. Senza namespace in NVS restano i default. */
static void read_nvs(tailscale_cfg_t *cfg, char *key, size_t key_sz, bool *forget)
{
    memset(cfg, 0, sizeof(*cfg));
    strcpy(cfg->hostname, DEFAULT_HOST);
    if (key && key_sz) key[0] = 0;
    if (forget) *forget = false;

    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) return;

    uint8_t u = 0;
    if (nvs_get_u8(h, "en", &u) == ESP_OK) cfg->enabled = (u != 0);

    char tmp[TS_HOST_MAX + 1];
    size_t n = sizeof(tmp);
    if (nvs_get_str(h, "host", tmp, &n) == ESP_OK && tailscale_mgr_hostname_valid(tmp)) {
        strcpy(cfg->hostname, tmp);
    }

    char kb[TS_KEY_MAX + 1];
    n = sizeof(kb);
    if (nvs_get_str(h, "key", kb, &n) == ESP_OK && tailscale_mgr_key_valid(kb)) {
        cfg->has_key = true;
        if (key && key_sz > strlen(kb)) strcpy(key, kb);
    }
    memset(kb, 0, sizeof(kb));

    if (forget && nvs_get_u8(h, "forget", &u) == ESP_OK) *forget = (u != 0);
    nvs_close(h);
}

esp_err_t tailscale_mgr_get(tailscale_cfg_t *out)
{
    if (!out) return ESP_ERR_INVALID_ARG;
    read_nvs(out, NULL, 0, NULL);
    return ESP_OK;
}

esp_err_t tailscale_mgr_set(bool enabled, const char *hostname, const char *authkey)
{
    if (!tailscale_mgr_hostname_valid(hostname)) return ESP_ERR_INVALID_ARG;
    if (authkey && authkey[0] && !tailscale_mgr_key_valid(authkey)) return ESP_ERR_INVALID_ARG;

    nvs_handle_t h;
    esp_err_t e = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (e != ESP_OK) return e;

    e = nvs_set_u8(h, "en", enabled ? 1 : 0);
    if (e == ESP_OK) e = nvs_set_str(h, "host", hostname);
    if (e == ESP_OK && authkey) {
        if (authkey[0]) {
            e = nvs_set_str(h, "key", authkey);
        } else {
            esp_err_t er = nvs_erase_key(h, "key");
            if (er != ESP_OK && er != ESP_ERR_NVS_NOT_FOUND) e = er;
        }
    }
    if (e == ESP_OK) e = nvs_commit(h);
    nvs_close(h);

    if (e == ESP_OK) {
        ESP_LOGI(TAG, "impostazioni salvate: abilitato=%d nome=%s%s", enabled ? 1 : 0, hostname,
                 authkey ? (authkey[0] ? " chiave aggiornata" : " chiave rimossa") : "");
    }
    return e;
}

esp_err_t tailscale_mgr_forget_node(void)
{
    nvs_handle_t h;
    esp_err_t e = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (e != ESP_OK) return e;
    e = nvs_set_u8(h, "forget", 1);
    if (e == ESP_OK) {
        esp_err_t er = nvs_erase_key(h, "key");
        if (er != ESP_OK && er != ESP_ERR_NVS_NOT_FOUND) e = er;
    }
    if (e == ESP_OK) e = nvs_commit(h);
    nvs_close(h);
    return e;
}

static void erase_key_nvs(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    esp_err_t e = nvs_erase_key(h, "key");
    if (e == ESP_OK) e = nvs_commit(h);
    nvs_close(h);
    if (e == ESP_OK) {
        s_key_in_nvs = false;
        ESP_LOGI(TAG, "chiave di autenticazione rimossa dalla memoria permanente");
    }
}

static void clear_forget_flag(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_erase_key(h, "forget");
    nvs_commit(h);
    nvs_close(h);
}

void tailscale_mgr_status(tailscale_status_t *st)
{
    memset(st, 0, sizeof(*st));
    st->state = -1;
    st->state_name = "non_avviato";
    microlink_t *ml = s_ml;
    if (!ml) return;
    st->state = (int)microlink_get_state(ml);
    st->state_name = state_name(st->state);
    if (microlink_is_connected(ml)) {
        microlink_ip_to_str(microlink_get_vpn_ip(ml), st->vpn_ip);
    }
}

bool tailscale_mgr_prime_peer(const char *host, int port)
{
    microlink_t *ml = s_ml;
    if (!ml || !host || port <= 0 || port > 65535) return false;
    uint32_t ip = microlink_parse_ip(host);
    if ((ip & 0xFFC00000u) != 0x64400000u) return false;   /* solo 100.64.0.0/10 */
    if (!microlink_is_connected(ml)) return false;
    microlink_tcp_socket_t *s = microlink_tcp_connect(ml, ip, (uint16_t)port, 12000);
    if (!s) return false;
    microlink_tcp_close(s);
    return true;
}

esp_err_t tailscale_mgr_login_url(char *buf, size_t len)
{
    microlink_t *ml = s_ml;
    if (!ml || !buf || len == 0) return ESP_ERR_INVALID_STATE;
    buf[0] = 0;
    return microlink_get_auth_url(ml, buf, len);
}

static bool sta_has_ip(void)
{
    esp_netif_t *n = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t ip;
    return n && esp_netif_get_ip_info(n, &ip) == ESP_OK && ip.ip.addr != 0;
}

static void ts_task(void *arg)
{
    (void)arg;

    /* la STA deve avere un IP stabile per 5 s */
    int ok = 0;
    while (ok < 5) {
        ok = sta_has_ip() ? ok + 1 : 0;
        vTaskDelay(pdMS_TO_TICKS(1000));
    }

    microlink_config_t cfg = {
        .auth_key = s_key,
        .device_name = s_host,
        .enable_derp = true,
        .enable_stun = true,
        .enable_disco = true,
        .max_peers = CONFIG_ML_MAX_PEERS,
        .wifi_tx_power_dbm = 0,   /* non toccare la potenza del WiFi */
    };

    microlink_t *ml = NULL;
    while (!ml) {
        ml = microlink_init(&cfg);
        if (!ml) {
            ESP_LOGE(TAG, "microlink_init fallita, riprovo tra 60 s");
            vTaskDelay(pdMS_TO_TICKS(60000));
        }
    }
    esp_err_t e;
    while ((e = microlink_start(ml)) != ESP_OK) {
        ESP_LOGE(TAG, "microlink_start: %s, riprovo tra 60 s", esp_err_to_name(e));
        vTaskDelay(pdMS_TO_TICKS(60000));
    }
    s_ml = ml;
    ESP_LOGI(TAG, "MicroLink avviato, nome=%s", s_host);

    int last = -1;
    bool joined = false;
    unsigned tick = 0;
    for (;;) {
        microlink_state_t st = microlink_get_state(ml);
        if ((int)st != last) {
            last = (int)st;
            ESP_LOGI(TAG, "stato: %s", state_name(last));
        }
        if (st == ML_STATE_CONNECTED && !joined) {
            joined = true;
            char ip[16];
            microlink_ip_to_str(microlink_get_vpn_ip(ml), ip);
            ESP_LOGI(TAG, "connesso alla tailnet, IP %s", ip);
            if (ERASE_KEY_AFTER_JOIN && s_key_in_nvs) erase_key_nvs();
        }
        if (++tick % 15 == 0) {
            ESP_LOGI(TAG, "stato=%s heap_int=%u psram=%u stack_min=%u", state_name(last),
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
                     (unsigned)uxTaskGetStackHighWaterMark(NULL));
        }
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}

void tailscale_mgr_start(void)
{
    tailscale_cfg_t cfg;
    bool forget = false;
    read_nvs(&cfg, s_key, sizeof(s_key), &forget);

    if (forget) {
        /* microlink_factory_reset() va chiamata prima di ogni init */
        esp_err_t e = microlink_factory_reset();
        ESP_LOGW(TAG, "nodo dimenticato (reset MicroLink): %s", esp_err_to_name(e));
        clear_forget_flag();
    }
    if (!cfg.enabled) {
        memset(s_key, 0, sizeof(s_key));
        ESP_LOGI(TAG, "Tailscale disattivato");
        return;
    }
    strcpy(s_host, cfg.hostname);
    s_key_in_nvs = cfg.has_key;
    if (xTaskCreate(ts_task, "tailscale", 6144, NULL, 2, NULL) != pdPASS) {
        ESP_LOGE(TAG, "impossibile creare il task Tailscale");
        return;
    }
    ESP_LOGI(TAG, "Tailscale attivo, nome=%s: avvio dopo la connessione WiFi", s_host);
}
