#include <stdio.h>
#include <string.h>
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "wifi_manager.h"

#define RETRY_DELAY_US   (5 * 1000000)
#define WATCH_PERIOD_US  (5 * 1000000)
#define AP_DELAY_MS      60000      /* senza rete per tanto tempo: compare la rete di recupero */
#define AP_SSID          "Termostato-Setup"
#define AP_MIN_PASS      8

static const char *TAG = "wifi";
static volatile bool s_connected;
static volatile bool s_ap_active;
static volatile int s_ap_clients;
static char s_ip[16] = "-";
static char s_ap_pass[65];
static int64_t s_down_since_ms;
static esp_timer_handle_t s_retry_timer;
static esp_timer_handle_t s_watch_timer;

static void retry_cb(void *arg)
{
    (void)arg;
    /* Con qualcuno collegato al recupero non si cerca la rete di casa:
     * la scansione farebbe cadere il suo collegamento. */
    if (s_ap_active && s_ap_clients > 0) {
        esp_timer_start_once(s_retry_timer, RETRY_DELAY_US);
        return;
    }
    esp_wifi_connect();
}

static void ap_start(void)
{
    wifi_config_t ap = {0};
    strlcpy((char *)ap.ap.ssid, AP_SSID, sizeof ap.ap.ssid);
    ap.ap.ssid_len = strlen(AP_SSID);
    strlcpy((char *)ap.ap.password, s_ap_pass, sizeof ap.ap.password);
    ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
    ap.ap.max_connection = 2;
    ap.ap.channel = 1;

    esp_err_t e = esp_wifi_set_mode(WIFI_MODE_APSTA);
    if (e == ESP_OK) {
        e = esp_wifi_set_config(WIFI_IF_AP, &ap);
    }
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "avvio rete di recupero fallito: %s", esp_err_to_name(e));
        return;
    }
    s_ap_active = true;
    ESP_LOGW(TAG, "rete non raggiunta: attivo la rete di recupero %s (pagina su http://192.168.4.1:8080)",
             AP_SSID);
}

static void ap_stop(void)
{
    esp_wifi_set_mode(WIFI_MODE_STA);
    s_ap_active = false;
    s_ap_clients = 0;
    ESP_LOGI(TAG, "rete ritrovata: rete di recupero spenta");
}

/* Ogni 5 s: se la rete manca da troppo accende il recupero, se è tornata lo spegne. */
static void watch_cb(void *arg)
{
    (void)arg;
    int64_t now = esp_timer_get_time() / 1000;
    if (s_connected) {
        s_down_since_ms = now;
        if (s_ap_active && s_ap_clients == 0) {
            ap_stop();
        }
        return;
    }
    if (!s_ap_active && s_ap_pass[0] && (now - s_down_since_ms) >= AP_DELAY_MS) {
        ap_start();
    }
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_event_sta_disconnected_t *e = (wifi_event_sta_disconnected_t *)data;
        s_connected = false;
        strcpy(s_ip, "-");
        ESP_LOGW(TAG, "disconnesso (motivo %d), riprovo tra 5 s", (int)e->reason);
        esp_timer_start_once(s_retry_timer, RETRY_DELAY_US);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STACONNECTED) {
        s_ap_clients++;
        ESP_LOGI(TAG, "dispositivo collegato alla rete di recupero");
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STADISCONNECTED) {
        if (s_ap_clients > 0) {
            s_ap_clients--;
        }
        ESP_LOGI(TAG, "dispositivo scollegato dalla rete di recupero");
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = (ip_event_got_ip_t *)data;
        snprintf(s_ip, sizeof s_ip, IPSTR, IP2STR(&e->ip_info.ip));
        s_connected = true;
        ESP_LOGI(TAG, "connesso, IP %s", s_ip);
    }
}

esp_err_t wifi_manager_start(const char *ssid, const char *password, const char *ap_password)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));

    const esp_timer_create_args_t targs = {
        .callback = retry_cb,
        .name = "wifi_retry",
    };
    ESP_ERROR_CHECK(esp_timer_create(&targs, &s_retry_timer));
    const esp_timer_create_args_t wargs = {
        .callback = watch_cb,
        .name = "wifi_watch",
    };
    ESP_ERROR_CHECK(esp_timer_create(&wargs, &s_watch_timer));

    if (ap_password && strlen(ap_password) >= AP_MIN_PASS && strlen(ap_password) < sizeof s_ap_pass) {
        strlcpy(s_ap_pass, ap_password, sizeof s_ap_pass);
    } else {
        ESP_LOGW(TAG, "password della rete di recupero assente o corta (minimo %d): recupero disattivato",
                 AP_MIN_PASS);
    }

    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL));

    wifi_config_t cfg = {0};
    strlcpy((char *)cfg.sta.ssid, ssid, sizeof cfg.sta.ssid);
    strlcpy((char *)cfg.sta.password, password, sizeof cfg.sta.password);
    cfg.sta.threshold.authmode = password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    cfg.sta.pmf_cfg.capable = true;

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &cfg));
    ESP_ERROR_CHECK(esp_wifi_start());

    s_down_since_ms = esp_timer_get_time() / 1000;
    ESP_ERROR_CHECK(esp_timer_start_periodic(s_watch_timer, WATCH_PERIOD_US));
    ESP_LOGI(TAG, "avvio connessione WiFi");
    return ESP_OK;
}

bool wifi_manager_is_connected(void)
{
    return s_connected;
}

int wifi_manager_rssi(void)
{
    wifi_ap_record_t ap;
    if (!s_connected || esp_wifi_sta_get_ap_info(&ap) != ESP_OK) {
        return 0;
    }
    return ap.rssi;
}

void wifi_manager_get_ip(char *buf, size_t len)
{
    strlcpy(buf, s_ip, len);
}
