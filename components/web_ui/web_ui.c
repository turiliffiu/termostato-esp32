#include "web_ui.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "mbedtls/base64.h"
#include "cJSON.h"
#include <stdlib.h>
#include "esp_system.h"
#include "auth_store.h"
#include "tailscale_mgr.h"

static const char *TAG = "web_ui";

#define ADMIN_USER "admin"
#define PASS_MIN   8
#define PASS_MAX   64
#define MAX_FAILS  5
#define LOCK_MS    60000

extern const char index_html_start[] asm("_binary_index_html_start");
extern const char index_html_end[]   asm("_binary_index_html_end");

extern const char settings_html_start[] asm("_binary_settings_html_start");
extern const char settings_html_end[]   asm("_binary_settings_html_end");

static char s_pass[PASS_MAX + 1];
extern const char network_html_start[] asm("_binary_network_html_start");
extern const char network_html_end[]   asm("_binary_network_html_end");
extern const char password_html_start[] asm("_binary_password_html_start");
extern const char password_html_end[]   asm("_binary_password_html_end");
extern const char tailscale_html_start[] asm("_binary_tailscale_html_start");
extern const char tailscale_html_end[]   asm("_binary_tailscale_html_end");
static net_settings_t s_net;
static bool s_net_from_nvs;
static web_cfg_get_cb_t s_cfg_get_cb;
static web_cfg_set_cb_t s_cfg_set_cb;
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

static bool pass_ok(const char *p)
{
    if (auth_store_has()) {
        return auth_store_verify(p);
    }
    return ct_equal(p, s_pass);   /* nessuna password in NVS: vale quella di config.h */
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
    bool ok_pass = pass_ok(colon + 1);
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

static esp_err_t send_json(httpd_req_t *req, const char *status, const char *body)
{
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, body);
}

static esp_err_t h_settings(httpd_req_t *req)
{
    if (!gate(req)) {
        return ESP_OK;
    }
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, settings_html_start, settings_html_end - settings_html_start - 1);
}

static esp_err_t h_cfg_get(httpd_req_t *req)
{
    if (!gate(req)) {
        return ESP_OK;
    }
    thermo_config_t c;
    s_cfg_get_cb(&c);
    char buf[200];
    snprintf(buf, sizeof buf,
             "{\"comfort\":%.1f,\"eco\":%.1f,\"manual\":%.1f,\"hyst\":%.2f,"
             "\"mode\":%d,\"enabled\":%s,\"timeout\":%lu}",
             (double)c.comfort_c, (double)c.eco_c, (double)c.manual_c, (double)c.hysteresis_c,
             (int)c.mode, c.enabled ? "true" : "false", (unsigned long)c.sensor_timeout_s);
    return send_json(req, "200 OK", buf);
}

static bool get_num(const cJSON *root, const char *key, double *out)
{
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(root, key);
    if (!cJSON_IsNumber(it) || !isfinite(it->valuedouble)) {
        return false;
    }
    *out = it->valuedouble;
    return true;
}

static void add_bad(char *err, size_t n, const char *name)
{
    strncat(err, " ", n - strlen(err) - 1);
    strncat(err, name, n - strlen(err) - 1);
}

static esp_err_t h_cfg_post(httpd_req_t *req)
{
    if (!gate(req)) {
        return ESP_OK;
    }
    /* Solo JSON: un form di un altro sito non può cambiare i valori. */
    char ct[40];
    if (httpd_req_get_hdr_value_str(req, "Content-Type", ct, sizeof ct) != ESP_OK ||
        strncmp(ct, "application/json", 16) != 0) {
        return send_json(req, "415 Unsupported Media Type",
                         "{\"ok\":false,\"error\":\"serve application/json\"}");
    }
    if (req->content_len == 0 || req->content_len > 300) {
        return send_json(req, "400 Bad Request",
                         "{\"ok\":false,\"error\":\"dimensione richiesta non valida\"}");
    }
    char body[301];
    size_t got = 0;
    while (got < req->content_len) {
        int r = httpd_req_recv(req, body + got, req->content_len - got);
        if (r <= 0) {
            return ESP_FAIL;
        }
        got += (size_t)r;
    }
    body[got] = 0;

    cJSON *root = cJSON_Parse(body);
    if (!root) {
        return send_json(req, "400 Bad Request", "{\"ok\":false,\"error\":\"JSON non valido\"}");
    }
    double comfort, eco, manual, hyst, mode, timeout;
    const cJSON *en = cJSON_GetObjectItemCaseSensitive(root, "enabled");
    bool ok = get_num(root, "comfort", &comfort) && get_num(root, "eco", &eco) &&
              get_num(root, "manual", &manual) && get_num(root, "hyst", &hyst) &&
              get_num(root, "mode", &mode) && get_num(root, "timeout", &timeout) &&
              cJSON_IsBool(en);
    bool enabled = cJSON_IsTrue(en);
    cJSON_Delete(root);
    if (!ok) {
        return send_json(req, "400 Bad Request",
                         "{\"ok\":false,\"error\":\"campi mancanti o non numerici\"}");
    }
    /* Limiti larghi, solo per rendere sicuri i cast: i limiti veri li applica thermo_config_sanitize. */
    if (fabs(comfort) > 1000 || fabs(eco) > 1000 || fabs(manual) > 1000 || fabs(hyst) > 1000 ||
        mode < 0 || mode > 2 || mode != floor(mode) ||
        timeout < 0 || timeout > 86400 || timeout != floor(timeout)) {
        return send_json(req, "400 Bad Request", "{\"ok\":false,\"error\":\"valori fuori limite\"}");
    }

    thermo_config_t n = {
        .comfort_c = (float)comfort,
        .eco_c = (float)eco,
        .manual_c = (float)manual,
        .hysteresis_c = (float)hyst,
        .mode = (thermo_mode_t)(int)mode,
        .enabled = enabled,
        .sensor_timeout_s = (uint32_t)timeout,
    };
    thermo_config_t chk = n;
    if (thermo_config_sanitize(&chk)) {
        char err[96] = "valori fuori limite:";
        if (chk.comfort_c != n.comfort_c)             add_bad(err, sizeof err, "comfort");
        if (chk.eco_c != n.eco_c)                     add_bad(err, sizeof err, "eco");
        if (chk.manual_c != n.manual_c)               add_bad(err, sizeof err, "manuale");
        if (chk.hysteresis_c != n.hysteresis_c)       add_bad(err, sizeof err, "isteresi");
        if (chk.sensor_timeout_s != n.sensor_timeout_s) add_bad(err, sizeof err, "timeout");
        char out[160];
        snprintf(out, sizeof out, "{\"ok\":false,\"error\":\"%s\"}", err);
        return send_json(req, "400 Bad Request", out);
    }
    if (!s_cfg_set_cb(&n)) {
        return send_json(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"occupato, riprova\"}");
    }
    ESP_LOGI(TAG, "nuova configurazione ricevuta dalla pagina web");
    return send_json(req, "200 OK", "{\"ok\":true}");
}

/* Legge il corpo JSON della richiesta. In caso di errore risponde e ritorna NULL. */
static cJSON *read_json(httpd_req_t *req, size_t max)
{
    char ct[40];
    if (httpd_req_get_hdr_value_str(req, "Content-Type", ct, sizeof ct) != ESP_OK ||
        strncmp(ct, "application/json", 16) != 0) {
        send_json(req, "415 Unsupported Media Type", "{\"ok\":false,\"error\":\"serve application/json\"}");
        return NULL;
    }
    if (req->content_len == 0 || req->content_len > max) {
        send_json(req, "400 Bad Request", "{\"ok\":false,\"error\":\"dimensione richiesta non valida\"}");
        return NULL;
    }
    char *body = malloc(req->content_len + 1);
    if (!body) {
        send_json(req, "500 Internal Server Error", "{\"ok\":false,\"error\":\"memoria esaurita\"}");
        return NULL;
    }
    size_t got = 0;
    while (got < req->content_len) {
        int r = httpd_req_recv(req, body + got, req->content_len - got);
        if (r <= 0) {
            memset(body, 0, got);
            free(body);
            return NULL;   /* connessione persa: nessuna risposta possibile */
        }
        got += (size_t)r;
    }
    body[got] = 0;
    cJSON *root = cJSON_Parse(body);
    memset(body, 0, got);   /* può contenere password */
    free(body);
    if (!root) {
        send_json(req, "400 Bad Request", "{\"ok\":false,\"error\":\"JSON non valido\"}");
    }
    return root;
}

/* Stringa JSON obbligatoria che sta nel buffer di destinazione (terminatore compreso). */
static bool get_str(const cJSON *root, const char *key, char *dst, size_t dst_size)
{
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(root, key);
    if (!cJSON_IsString(it) || it->valuestring == NULL || strlen(it->valuestring) >= dst_size) {
        return false;
    }
    strlcpy(dst, it->valuestring, dst_size);
    return true;
}

static void restart_cb(void *arg)
{
    (void)arg;
    esp_restart();
}

/* Riavvio fra 2 s, il tempo di far arrivare la risposta al browser. */
static void schedule_restart(void)
{
    static esp_timer_handle_t t;
    if (t) {
        return;
    }
    const esp_timer_create_args_t a = { .callback = restart_cb, .name = "web_restart" };
    if (esp_timer_create(&a, &t) == ESP_OK) {
        esp_timer_start_once(t, 2000000);
    }
}

static esp_err_t h_network(httpd_req_t *req)
{
    if (!gate(req)) {
        return ESP_OK;
    }
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, network_html_start, network_html_end - network_html_start - 1);
}

/* Impostazioni di rete in uso. Le password non escono mai dalla scheda. */
static esp_err_t h_net_get(httpd_req_t *req)
{
    if (!gate(req)) {
        return ESP_OK;
    }
    cJSON *o = cJSON_CreateObject();
    if (!o) {
        return send_json(req, "500 Internal Server Error", "{\"ok\":false,\"error\":\"memoria esaurita\"}");
    }
    cJSON_AddStringToObject(o, "ssid", s_net.wifi_ssid);
    cJSON_AddStringToObject(o, "mqtt_host", s_net.mqtt_host);
    cJSON_AddNumberToObject(o, "mqtt_port", s_net.mqtt_port);
    cJSON_AddStringToObject(o, "mqtt_user", s_net.mqtt_user);
    cJSON_AddBoolToObject(o, "from_nvs", s_net_from_nvs);
    char *txt = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    if (!txt) {
        return send_json(req, "500 Internal Server Error", "{\"ok\":false,\"error\":\"memoria esaurita\"}");
    }
    esp_err_t r = send_json(req, "200 OK", txt);
    cJSON_free(txt);
    return r;
}

static esp_err_t h_net_post(httpd_req_t *req)
{
    if (!gate(req)) {
        return ESP_OK;
    }
    cJSON *root = read_json(req, 512);
    if (!root) {
        return ESP_OK;
    }
    net_settings_t n = s_net;   /* base: valori in uso; le password vuote restano invariate */
    char wp[NETCFG_PASS_MAX + 1];
    char mp[NETCFG_PASS_MAX + 1];
    const cJSON *port = cJSON_GetObjectItemCaseSensitive(root, "mqtt_port");
    bool ok = get_str(root, "ssid", n.wifi_ssid, sizeof n.wifi_ssid) &&
              get_str(root, "mqtt_host", n.mqtt_host, sizeof n.mqtt_host) &&
              get_str(root, "mqtt_user", n.mqtt_user, sizeof n.mqtt_user) &&
              get_str(root, "wifi_pass", wp, sizeof wp) &&
              get_str(root, "mqtt_pass", mp, sizeof mp) &&
              cJSON_IsNumber(port) && port->valuedouble >= 1 && port->valuedouble <= 65535 &&
              port->valuedouble == floor(port->valuedouble);
    if (ok) {
        n.mqtt_port = (uint16_t)port->valuedouble;
        if (wp[0]) {
            strlcpy(n.wifi_pass, wp, sizeof n.wifi_pass);
        }
        if (mp[0]) {
            strlcpy(n.mqtt_pass, mp, sizeof n.mqtt_pass);
        }
    }
    cJSON_Delete(root);
    memset(wp, 0, sizeof wp);
    memset(mp, 0, sizeof mp);
    if (!ok) {
        memset(&n, 0, sizeof n);
        return send_json(req, "400 Bad Request", "{\"ok\":false,\"error\":\"campi mancanti o non validi\"}");
    }
    if (!net_settings_valid(&n)) {
        memset(&n, 0, sizeof n);
        return send_json(req, "400 Bad Request",
                         "{\"ok\":false,\"error\":\"valori non validi: rete 1-32 caratteri, password WiFi 8-64, broker non vuoto\"}");
    }
    esp_err_t e = net_settings_save(&n);
    memset(&n, 0, sizeof n);
    if (e != ESP_OK) {
        return send_json(req, "500 Internal Server Error", "{\"ok\":false,\"error\":\"salvataggio fallito\"}");
    }
    ESP_LOGI(TAG, "impostazioni di rete salvate: riavvio tra 2 s");
    schedule_restart();
    return send_json(req, "200 OK", "{\"ok\":true,\"reboot\":true}");
}

static esp_err_t h_net_reset(httpd_req_t *req)
{
    if (!gate(req)) {
        return ESP_OK;
    }
    cJSON *root = read_json(req, 64);
    if (!root) {
        return ESP_OK;
    }
    bool yes = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "confirm"));
    cJSON_Delete(root);
    if (!yes) {
        return send_json(req, "400 Bad Request", "{\"ok\":false,\"error\":\"conferma mancante\"}");
    }
    if (net_settings_clear() != ESP_OK) {
        return send_json(req, "500 Internal Server Error", "{\"ok\":false,\"error\":\"cancellazione fallita\"}");
    }
    ESP_LOGI(TAG, "impostazioni di rete cancellate: riavvio tra 2 s");
    schedule_restart();
    return send_json(req, "200 OK", "{\"ok\":true,\"reboot\":true}");
}

static esp_err_t h_password(httpd_req_t *req)
{
    if (!gate(req)) {
        return ESP_OK;
    }
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, password_html_start, (ssize_t)(password_html_end - password_html_start) - 1);
}

static esp_err_t h_pw_post(httpd_req_t *req)
{
    if (!gate(req)) {
        return ESP_OK;
    }
    cJSON *root = read_json(req, 384);
    if (!root) {
        return ESP_OK;
    }
    char cur[AUTH_PASS_MAX + 1];
    char nw[AUTH_PASS_MAX + 1];
    bool ok = get_str(root, "current", cur, sizeof cur) && get_str(root, "new", nw, sizeof nw);
    cJSON_Delete(root);
    if (!ok) {
        memset(cur, 0, sizeof cur);
        memset(nw, 0, sizeof nw);
        return send_json(req, "400 Bad Request", "{\"ok\":false,\"error\":\"campi mancanti o non validi\"}");
    }
    if (!pass_ok(cur)) {
        memset(cur, 0, sizeof cur);
        memset(nw, 0, sizeof nw);
        return send_json(req, "403 Forbidden", "{\"ok\":false,\"error\":\"password attuale errata\"}");
    }
    if (!auth_store_pass_valid(nw)) {
        memset(cur, 0, sizeof cur);
        memset(nw, 0, sizeof nw);
        return send_json(req, "400 Bad Request",
                         "{\"ok\":false,\"error\":\"nuova password non valida: 8-64 caratteri ASCII\"}");
    }
    if (ct_equal(cur, nw)) {
        memset(cur, 0, sizeof cur);
        memset(nw, 0, sizeof nw);
        return send_json(req, "400 Bad Request",
                         "{\"ok\":false,\"error\":\"la nuova password deve essere diversa\"}");
    }
    esp_err_t e = auth_store_set(nw);
    memset(cur, 0, sizeof cur);
    memset(nw, 0, sizeof nw);
    if (e != ESP_OK) {
        return send_json(req, "500 Internal Server Error", "{\"ok\":false,\"error\":\"salvataggio fallito\"}");
    }
    ESP_LOGI(TAG, "password amministratore cambiata");
    return send_json(req, "200 OK", "{\"ok\":true}");
}

void web_ui_set_net(const net_settings_t *active, bool from_nvs)
{
    s_net = *active;
    s_net_from_nvs = from_nvs;
}

static esp_err_t h_tailscale(httpd_req_t *req)
{
    if (!gate(req)) {
        return ESP_OK;
    }
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, tailscale_html_start, (ssize_t)(tailscale_html_end - tailscale_html_start) - 1);
}

static esp_err_t h_ts_get(httpd_req_t *req)
{
    if (!gate(req)) {
        return ESP_OK;
    }
    tailscale_cfg_t c;
    tailscale_status_t st;
    tailscale_mgr_get(&c);
    tailscale_mgr_status(&st);
    cJSON *o = cJSON_CreateObject();
    if (!o) {
        return send_json(req, "500 Internal Server Error", "{\"ok\":false,\"error\":\"memoria esaurita\"}");
    }
    cJSON_AddBoolToObject(o, "enabled", c.enabled);
    cJSON_AddStringToObject(o, "hostname", c.hostname);
    cJSON_AddBoolToObject(o, "has_key", c.has_key);
    cJSON_AddStringToObject(o, "state", st.state_name);
    cJSON_AddStringToObject(o, "vpn_ip", st.vpn_ip);
    if (strcmp(st.state_name, "login_richiesto") == 0) {
        char url[300];
        if (tailscale_mgr_login_url(url, sizeof url) == ESP_OK && url[0]) {
            cJSON_AddStringToObject(o, "login_url", url);
        }
    }
    char *txt = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    if (!txt) {
        return send_json(req, "500 Internal Server Error", "{\"ok\":false,\"error\":\"memoria esaurita\"}");
    }
    esp_err_t r = send_json(req, "200 OK", txt);
    cJSON_free(txt);
    return r;
}

static esp_err_t h_ts_post(httpd_req_t *req)
{
    if (!gate(req)) {
        return ESP_OK;
    }
    cJSON *root = read_json(req, 512);
    if (!root) {
        return ESP_OK;
    }
    const cJSON *en = cJSON_GetObjectItemCaseSensitive(root, "enabled");
    const cJSON *hn = cJSON_GetObjectItemCaseSensitive(root, "hostname");
    const cJSON *ak = cJSON_GetObjectItemCaseSensitive(root, "authkey");
    char host[TS_HOST_MAX + 1] = "";
    char key[TS_KEY_MAX + 1] = "";
    bool have_key = false;
    bool ok = cJSON_IsBool(en) && cJSON_IsString(hn) && hn->valuestring &&
              strlen(hn->valuestring) <= TS_HOST_MAX;
    if (ok) {
        snprintf(host, sizeof host, "%s", hn->valuestring);
        if (ak) {
            ok = cJSON_IsString(ak) && ak->valuestring && strlen(ak->valuestring) <= TS_KEY_MAX;
            if (ok) {
                snprintf(key, sizeof key, "%s", ak->valuestring);
                have_key = true;
            }
        }
    }
    bool enabled = ok && cJSON_IsTrue(en);
    cJSON_Delete(root);
    if (!ok) {
        memset(key, 0, sizeof key);
        return send_json(req, "400 Bad Request", "{\"ok\":false,\"error\":\"campi mancanti o non validi\"}");
    }
    if (!tailscale_mgr_hostname_valid(host)) {
        memset(key, 0, sizeof key);
        return send_json(req, "400 Bad Request",
                         "{\"ok\":false,\"error\":\"nome non valido: 1-32 caratteri, minuscole, numeri e trattino\"}");
    }
    if (have_key && key[0] && !tailscale_mgr_key_valid(key)) {
        memset(key, 0, sizeof key);
        return send_json(req, "400 Bad Request",
                         "{\"ok\":false,\"error\":\"chiave non valida: deve iniziare con tskey-\"}");
    }
    esp_err_t e = tailscale_mgr_set(enabled, host, have_key ? key : NULL);
    memset(key, 0, sizeof key);
    if (e != ESP_OK) {
        return send_json(req, "500 Internal Server Error", "{\"ok\":false,\"error\":\"salvataggio fallito\"}");
    }
    ESP_LOGI(TAG, "impostazioni Tailscale salvate, riavvio");
    schedule_restart();
    return send_json(req, "200 OK", "{\"ok\":true}");
}

static esp_err_t h_ts_forget(httpd_req_t *req)
{
    if (!gate(req)) {
        return ESP_OK;
    }
    cJSON *root = read_json(req, 64);
    if (!root) {
        return ESP_OK;
    }
    cJSON_Delete(root);
    if (tailscale_mgr_forget_node() != ESP_OK) {
        return send_json(req, "500 Internal Server Error", "{\"ok\":false,\"error\":\"operazione fallita\"}");
    }
    ESP_LOGW(TAG, "Tailscale: nodo da dimenticare al riavvio");
    schedule_restart();
    return send_json(req, "200 OK", "{\"ok\":true}");
}

esp_err_t web_ui_start(uint16_t port, const char *admin_password, web_status_cb_t status_cb,
                       web_cfg_get_cb_t cfg_get_cb, web_cfg_set_cb_t cfg_set_cb)
{
    if (!admin_password || !status_cb || !cfg_get_cb || !cfg_set_cb ||
        strlen(admin_password) < PASS_MIN || strlen(admin_password) > PASS_MAX) {
        ESP_LOGE(TAG, "password amministratore assente o non valida (minimo %d caratteri): pagina web NON avviata",
                 PASS_MIN);
        return ESP_ERR_INVALID_ARG;
    }
    snprintf(s_pass, sizeof s_pass, "%s", admin_password);
    s_status_cb = status_cb;
    s_cfg_get_cb = cfg_get_cb;
    s_cfg_set_cb = cfg_set_cb;

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = port;
    cfg.stack_size = 8192;
    cfg.max_uri_handlers = 20;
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
    const httpd_uri_t sett = { .uri = "/settings", .method = HTTP_GET, .handler = h_settings };
    const httpd_uri_t cg = { .uri = "/api/config", .method = HTTP_GET, .handler = h_cfg_get };
    const httpd_uri_t cp = { .uri = "/api/config", .method = HTTP_POST, .handler = h_cfg_post };
    httpd_register_uri_handler(srv, &sett);
    httpd_register_uri_handler(srv, &cg);
    httpd_register_uri_handler(srv, &cp);
    const httpd_uri_t pn = { .uri = "/network", .method = HTTP_GET, .handler = h_network };
    const httpd_uri_t ng = { .uri = "/api/network", .method = HTTP_GET, .handler = h_net_get };
    const httpd_uri_t np = { .uri = "/api/network", .method = HTTP_POST, .handler = h_net_post };
    const httpd_uri_t nr = { .uri = "/api/network/reset", .method = HTTP_POST, .handler = h_net_reset };
    httpd_register_uri_handler(srv, &pn);
    httpd_register_uri_handler(srv, &ng);
    httpd_register_uri_handler(srv, &np);
    httpd_register_uri_handler(srv, &nr);
    const httpd_uri_t pw = { .uri = "/password", .method = HTTP_GET, .handler = h_password };
    const httpd_uri_t pwp = { .uri = "/api/password", .method = HTTP_POST, .handler = h_pw_post };
    httpd_register_uri_handler(srv, &pw);
    httpd_register_uri_handler(srv, &pwp);
    const httpd_uri_t ts = { .uri = "/tailscale", .method = HTTP_GET, .handler = h_tailscale };
    const httpd_uri_t tsg = { .uri = "/api/tailscale", .method = HTTP_GET, .handler = h_ts_get };
    const httpd_uri_t tsp = { .uri = "/api/tailscale", .method = HTTP_POST, .handler = h_ts_post };
    const httpd_uri_t tsf = { .uri = "/api/tailscale/forget", .method = HTTP_POST, .handler = h_ts_forget };
    httpd_register_uri_handler(srv, &ts);
    httpd_register_uri_handler(srv, &tsg);
    httpd_register_uri_handler(srv, &tsp);
    httpd_register_uri_handler(srv, &tsf);
    ESP_LOGI(TAG, "pagina web in ascolto sulla porta %u", (unsigned)port);
    return ESP_OK;
}
