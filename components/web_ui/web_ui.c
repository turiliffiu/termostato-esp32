#include "web_ui.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "mbedtls/base64.h"

static const char *TAG = "web_ui";

#define ADMIN_USER "admin"
#define PASS_MIN   8
#define PASS_MAX   64
#define MAX_FAILS  5
#define LOCK_MS    60000

extern const char index_html_start[] asm("_binary_index_html_start");
extern const char index_html_end[]   asm("_binary_index_html_end");

static char s_pass[PASS_MAX + 1];
static web_status_cb_t s_status_cb;
static int s_fails;
static int64_t s_lock_until_ms;

typedef enum { AUTH_NONE, AUTH_OK, AUTH_BAD } auth_t;

static bool ct_equal(const char *a, const char *b)
{
    size_t la = strlen(a);
    size_t lb = strlen(b);
    size_t n = la < lb ? la : lb;
    unsigned char diff = (la != lb);
    for (size_t i = 0; i < n; i++) {
        diff |= (unsigned char)(a[i] ^ b[i]);
    }
    return diff == 0;
}

static auth_t check_auth(httpd_req_t *req)
{
    char hdr[160];
    if (httpd_req_get_hdr_value_str(req, "Authorization", hdr, sizeof hdr) != ESP_OK) {
        return AUTH_NONE;
    }
    if (strncmp(hdr, "Basic ", 6) != 0) {
        return AUTH_BAD;
    }
    unsigned char dec[100];
    size_t olen = 0;
    if (mbedtls_base64_decode(dec, sizeof dec - 1, &olen,
                              (const unsigned char *)hdr + 6, strlen(hdr + 6)) != 0) {
        return AUTH_BAD;
    }
    dec[olen] = 0;
    char *colon = strchr((char *)dec, ':');
    if (!colon) {
        memset(dec, 0, sizeof dec);
        return AUTH_BAD;
    }
    *colon = 0;
    bool ok_user = ct_equal((char *)dec, ADMIN_USER);
    bool ok_pass = ct_equal(colon + 1, s_pass);
    memset(dec, 0, sizeof dec);
    return (ok_user && ok_pass) ? AUTH_OK : AUTH_BAD;
}

/* true = la richiesta può proseguire; false = ha già risposto (401/429). */
static bool gate(httpd_req_t *req)
{
    int64_t now = esp_timer_get_time() / 1000;
    if (now < s_lock_until_ms) {
        httpd_resp_set_status(req, "429 Too Many Requests");
        httpd_resp_set_type(req, "text/plain");
        httpd_resp_sendstr(req, "Troppi tentativi, riprova tra un minuto");
        return false;
    }
    auth_t a = check_auth(req);
    if (a == AUTH_OK) {
        s_fails = 0;
        return true;
    }
    if (a == AUTH_BAD && ++s_fails >= MAX_FAILS) {
        s_fails = 0;
        s_lock_until_ms = now + LOCK_MS;
        ESP_LOGW(TAG, "troppi accessi falliti: blocco per 60 s");
    }
    httpd_resp_set_status(req, "401 Unauthorized");
    httpd_resp_set_hdr(req, "WWW-Authenticate", "Basic realm=\"Termostato\"");
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_sendstr(req, "Accesso negato");
    return false;
}

static void num(char *dst, size_t n, float v, int dec, bool valid)
{
    if (valid && isfinite(v)) {
        snprintf(dst, n, "%.*f", dec, v);
    } else {
        snprintf(dst, n, "null");
    }
}

static esp_err_t h_root(httpd_req_t *req)
{
    if (!gate(req)) {
        return ESP_OK;
    }
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, index_html_start, index_html_end - index_html_start - 1);
}

/* Il browser chiede sempre l'icona: risposta vuota senza autenticazione (evita il 404 nel log). */
static esp_err_t h_favicon(httpd_req_t *req)
{
    httpd_resp_set_status(req, "204 No Content");
    return httpd_resp_send(req, NULL, 0);
}

static esp_err_t h_status(httpd_req_t *req)
{
    if (!gate(req)) {
        return ESP_OK;
    }
    web_status_t st;
    memset(&st, 0, sizeof st);
    s_status_cb(&st);

    char t[16], h[16], tg[16];
    num(t, sizeof t, st.temp_c, 1, !st.sensor_fault);
    num(h, sizeof h, st.hum_pct, 0, !st.sensor_fault);
    num(tg, sizeof tg, st.target_c, 1, true);

    char buf[320];
    snprintf(buf, sizeof buf,
             "{\"temp\":%s,\"hum\":%s,\"target\":%s,\"mode\":\"%s\",\"heating\":%s,"
             "\"fault\":%s,\"wifi\":%s,\"mqtt\":%s,\"rssi\":%d,\"ip\":\"%s\",\"uptime\":%lu}",
             t, h, tg, st.mode,
             st.relay_on ? "true" : "false", st.sensor_fault ? "true" : "false",
             st.wifi_ok ? "true" : "false", st.mqtt_ok ? "true" : "false",
             st.rssi, st.ip, (unsigned long)st.uptime_s);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, buf);
}

esp_err_t web_ui_start(uint16_t port, const char *admin_password, web_status_cb_t status_cb)
{
    if (!admin_password || !status_cb ||
        strlen(admin_password) < PASS_MIN || strlen(admin_password) > PASS_MAX) {
        ESP_LOGE(TAG, "password amministratore assente o non valida (minimo %d caratteri): pagina web NON avviata",
                 PASS_MIN);
        return ESP_ERR_INVALID_ARG;
    }
    snprintf(s_pass, sizeof s_pass, "%s", admin_password);
    s_status_cb = status_cb;

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = port;
    cfg.stack_size = 6144;
    cfg.max_open_sockets = 4;
    cfg.lru_purge_enable = true;

    httpd_handle_t srv = NULL;
    esp_err_t e = httpd_start(&srv, &cfg);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "avvio del server fallito: %s", esp_err_to_name(e));
        return e;
    }
    const httpd_uri_t root = { .uri = "/", .method = HTTP_GET, .handler = h_root };
    const httpd_uri_t st = { .uri = "/api/status", .method = HTTP_GET, .handler = h_status };
    httpd_register_uri_handler(srv, &root);
    httpd_register_uri_handler(srv, &st);
    const httpd_uri_t fav = { .uri = "/favicon.ico", .method = HTTP_GET, .handler = h_favicon };
    httpd_register_uri_handler(srv, &fav);
    ESP_LOGI(TAG, "pagina web in ascolto sulla porta %u", (unsigned)port);
    return ESP_OK;
}
