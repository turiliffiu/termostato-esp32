#include "net_settings.h"
#include <string.h>
#include "esp_log.h"
#include "nvs.h"

static const char *TAG = "net_settings";
#define NS "netcfg"

static bool terminated(const char *s, size_t cap)
{
    return memchr(s, '\0', cap) != NULL;
}

bool net_settings_valid(const net_settings_t *s)
{
    if (!terminated(s->wifi_ssid, sizeof s->wifi_ssid) ||
        !terminated(s->wifi_pass, sizeof s->wifi_pass) ||
        !terminated(s->mqtt_host, sizeof s->mqtt_host) ||
        !terminated(s->mqtt_user, sizeof s->mqtt_user) ||
        !terminated(s->mqtt_pass, sizeof s->mqtt_pass)) {
        return false;
    }
    size_t ssid = strlen(s->wifi_ssid);
    size_t wp = strlen(s->wifi_pass);
    if (ssid < 1 || ssid > NETCFG_SSID_MAX) {
        return false;
    }
    if (wp < 8 || wp > NETCFG_PASS_MAX) {
        return false;
    }
    if (strlen(s->mqtt_host) < 1) {
        return false;
    }
    if (s->mqtt_port == 0) {
        return false;
    }
    return true;
}

static bool get_str(nvs_handle_t h, const char *key, char *dst, size_t cap)
{
    size_t n = cap;
    return nvs_get_str(h, key, dst, &n) == ESP_OK;
}

bool net_settings_load(net_settings_t *out, const net_settings_t *defaults)
{
    *out = *defaults;
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    net_settings_t t = *defaults;
    uint8_t set = 0;
    bool ok = nvs_get_u8(h, "set", &set) == ESP_OK && set == 1 &&
              get_str(h, "ssid", t.wifi_ssid, sizeof t.wifi_ssid) &&
              get_str(h, "wpass", t.wifi_pass, sizeof t.wifi_pass) &&
              get_str(h, "mhost", t.mqtt_host, sizeof t.mqtt_host) &&
              nvs_get_u16(h, "mport", &t.mqtt_port) == ESP_OK &&
              get_str(h, "muser", t.mqtt_user, sizeof t.mqtt_user) &&
              get_str(h, "mpass", t.mqtt_pass, sizeof t.mqtt_pass);
    nvs_close(h);
    if (!ok) {
        return false;
    }
    if (!net_settings_valid(&t)) {
        ESP_LOGW(TAG, "impostazioni in NVS non valide, uso quelle iniziali");
        return false;
    }
    *out = t;
    return true;
}

esp_err_t net_settings_save(const net_settings_t *s)
{
    if (!net_settings_valid(s)) {
        return ESP_ERR_INVALID_ARG;
    }
    nvs_handle_t h;
    esp_err_t e = nvs_open(NS, NVS_READWRITE, &h);
    if (e != ESP_OK) {
        return e;
    }
    e = nvs_set_str(h, "ssid", s->wifi_ssid);
    if (e == ESP_OK) e = nvs_set_str(h, "wpass", s->wifi_pass);
    if (e == ESP_OK) e = nvs_set_str(h, "mhost", s->mqtt_host);
    if (e == ESP_OK) e = nvs_set_u16(h, "mport", s->mqtt_port);
    if (e == ESP_OK) e = nvs_set_str(h, "muser", s->mqtt_user);
    if (e == ESP_OK) e = nvs_set_str(h, "mpass", s->mqtt_pass);
    if (e == ESP_OK) e = nvs_set_u8(h, "set", 1);
    if (e == ESP_OK) e = nvs_commit(h);
    nvs_close(h);
    return e;
}

esp_err_t net_settings_clear(void)
{
    nvs_handle_t h;
    esp_err_t e = nvs_open(NS, NVS_READWRITE, &h);
    if (e != ESP_OK) {
        return e;
    }
    e = nvs_erase_all(h);
    if (e == ESP_OK) e = nvs_commit(h);
    nvs_close(h);
    return e;
}
