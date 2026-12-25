// Termostato: il controllo (sensore -> logica -> relè) e' separato da display e rete
#include <stdio.h>
#include <string.h>
#include "tailscale_mgr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_task_wdt.h"
#include "nvs_flash.h"
#include "aht10.h"
#include "display.h"
#include "mqtt_ha.h"
#include "relay.h"
#include "thermostat.h"
#include "thermostat_nvs.h"
#include "wifi_manager.h"
#include "config.h"
#include "net_settings.h"
#include "web_ui.h"
#include <stdio.h>
#include "esp_system.h"
#include <string.h>

#define I2C_SDA_GPIO      8
#define I2C_SCL_GPIO      9
#define RELAY_GPIO        4
#define CONTROL_PERIOD_MS 2000
#define NVS_SAVE_DELAY_MS 10000

/* 1 = prova su banco: target = temperatura iniziale + 0.5, isteresi 0.2,
 * timeout sensore 60 s. Mettere 0 per il funzionamento reale. */
#define THERMO_HW_TEST 0

/* Prova del messaggio di guasto sul display: 1 = finto guasto sensore da 20 s a 90 s
 * (timeout 30 s solo in RAM). Non inviare comandi da HA durante la prova. 0 = reale. */
#define THERMO_SIM_FAULT 0

/* Prova NVS rete: 1 = in un solo avvio salva, rilegge, confronta, verifica il rifiuto di valori
 * non validi e cancella (non lascia nulla salvato). 0 = normale. */
#define NETCFG_TEST 0

static const char *TAG = "termostato";
static thermostat_t s_thermo;          /* toccato solo dal task di controllo (dopo l'avvio) */
static aht10_t s_sensor;
static display_data_t s_snap;
static portMUX_TYPE s_snap_lock = portMUX_INITIALIZER_UNLOCKED;
static QueueHandle_t s_cmd_queue;
static QueueHandle_t s_web_cfg_queue;   /* configurazioni complete dalla pagina web */
static thermo_config_t s_cfg_snap;      /* copia di s_thermo.cfg per il server web (protetta da s_snap_lock) */
static int64_t s_save_at_ms;           /* 0 = niente da salvare */

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

static const char *mode_name(const thermostat_t *t)
{
    if (!t->cfg.enabled) {
        return "SPENTO";
    }
    if (t->sensor_fault) {
        return "GUASTO";
    }
    switch (t->cfg.mode) {
    case THERMO_MODE_ECO:    return "ECO";
    case THERMO_MODE_MANUAL: return "MANUALE";
    default:                 return "COMFORT";
    }
}

/* Applica un comando MQTT su una copia: se la sanificazione la modifica, il valore
 * era fuori limite e il comando viene rifiutato (niente valori predefiniti a sorpresa). */
static void apply_command(const mqtt_ha_cmd_t *c)
{
    thermo_config_t n = s_thermo.cfg;
    switch (c->type) {
    case MQTT_CMD_MODE:
        n.enabled = (c->value > 0.5f);
        break;
    case MQTT_CMD_PRESET:
        n.mode = (thermo_mode_t)(int)c->value;
        break;
    case MQTT_CMD_TARGET:
        if (n.mode == THERMO_MODE_ECO) {
            n.eco_c = c->value;
        } else if (n.mode == THERMO_MODE_MANUAL) {
            n.manual_c = c->value;
        } else {
            n.comfort_c = c->value;
        }
        break;
    default:
        return;
    }
    thermo_config_t check = n;
    if (thermo_config_sanitize(&check)) {
        ESP_LOGW(TAG, "comando fuori limite, ignorato");
        return;
    }
    s_thermo.cfg = n;
    s_save_at_ms = now_ms() + NVS_SAVE_DELAY_MS;
    ESP_LOGI(TAG, "comando applicato: abilitato=%d modo=%d target=%.1f",
             (int)n.enabled, (int)n.mode, (double)thermo_target(&s_thermo));
}

/* Applica una configurazione completa arrivata dalla pagina web. Il server l'ha già controllata,
 * ma si ricontrolla qui: se la sanificazione la modifica, viene rifiutata. */
static void apply_web_config(const thermo_config_t *w)
{
    thermo_config_t check = *w;
    if (thermo_config_sanitize(&check)) {
        ESP_LOGW(TAG, "configurazione web fuori limite, ignorata");
        return;
    }
    s_thermo.cfg = *w;
    s_save_at_ms = now_ms() + NVS_SAVE_DELAY_MS;
    ESP_LOGI(TAG, "configurazione da pagina web applicata: abilitato=%d modo=%d target=%.1f",
             (int)w->enabled, (int)w->mode, (double)thermo_target(&s_thermo));
}

static void control_task(void *arg)
{
    (void)arg;
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));   /* se si blocca: riavvio, relè OFF */

    float last_t = 0, last_h = 0;
    bool ever_valid = false;
#if THERMO_HW_TEST
    bool test_armed = false;
#endif

    while (1) {
        esp_task_wdt_reset();

        float t = 0, h = 0;
        bool valid = (s_sensor.dev != NULL) && (aht10_read(&s_sensor, &t, &h) == ESP_OK);
        if (valid) {
            last_t = t;
            last_h = h;
            ever_valid = true;
        }

#if THERMO_HW_TEST
        if (valid && !test_armed) {
            s_thermo.cfg.mode = THERMO_MODE_MANUAL;
            s_thermo.cfg.manual_c = t + 0.5f;
            s_thermo.cfg.hysteresis_c = 0.2f;
            s_thermo.cfg.sensor_timeout_s = 60;
            test_armed = true;
            ESP_LOGW(TAG, "PROVA SU BANCO: target %.1f, isteresi 0.2, timeout sensore 60 s",
                     s_thermo.cfg.manual_c);
        }
#endif

#if THERMO_SIM_FAULT
        {
            static bool sim_armed;
            if (!sim_armed) {
                s_thermo.cfg.sensor_timeout_s = 30;
                sim_armed = true;
            }
            int64_t tt = now_ms();
            if (tt > 20000 && tt < 90000) {
                valid = false;
            }
        }
#endif
        bool heat = thermo_step(&s_thermo, valid, t, now_ms());
        relay_set(heat);

        ESP_LOGI(TAG, "T=%.1f target=%.1f caldaia=%s sensore=%s",
                 last_t, thermo_target(&s_thermo), heat ? "ON" : "OFF",
                 s_thermo.sensor_fault ? "GUASTO" : "ok");

        display_data_t d = {
            .temp_c = last_t,
            .hum_pct = last_h,
            .target_c = thermo_target(&s_thermo),
            .mode = mode_name(&s_thermo),
            .relay_on = relay_get(),
            .sensor_fault = s_thermo.sensor_fault,
        };
        taskENTER_CRITICAL(&s_snap_lock);
        s_snap = d;
        s_cfg_snap = s_thermo.cfg;
        taskEXIT_CRITICAL(&s_snap_lock);

        mqtt_ha_state_t ms = {
            .temp_valid = ever_valid,
            .temp_c = last_t,
            .hum_pct = last_h,
            .target_c = thermo_target(&s_thermo),
            .enabled = s_thermo.cfg.enabled,
            .preset = (int)s_thermo.cfg.mode,
            .heating = heat,
            .fault = s_thermo.sensor_fault,
            .rssi = wifi_manager_rssi(),
        };
        mqtt_ha_publish_state(&ms);

        /* Attesa del prossimo ciclo: un comando da MQTT la interrompe. */
        mqtt_ha_cmd_t cmd;
        if (xQueueReceive(s_cmd_queue, &cmd, pdMS_TO_TICKS(CONTROL_PERIOD_MS)) == pdTRUE) {
            apply_command(&cmd);
        }
        thermo_config_t wc;
        if (xQueueReceive(s_web_cfg_queue, &wc, 0) == pdTRUE) {
            apply_web_config(&wc);
        }

        if (s_save_at_ms != 0 && now_ms() >= s_save_at_ms) {
            s_save_at_ms = 0;
            esp_err_t err = thermo_nvs_save(&s_thermo.cfg);
            ESP_LOGI(TAG, "configurazione salvata in NVS (%s)", esp_err_to_name(err));
        }
    }
}

/* Broker MQTT sulla tailnet: MicroLink crea la sessione WireGuard con un nodo solo quando e'
 * lui a iniziare o quando si usa la sua API TCP. Il client MQTT (socket normali) non la attiva:
 * finche' MQTT non e' connesso la prepariamo noi, ogni 5 s. */
static char s_prime_host[64];
static int s_prime_port;

static void mqtt_prime_task(void *arg)
{
    (void)arg;
    while (1) {
        if (!mqtt_ha_is_connected() && tailscale_mgr_prime_peer(s_prime_host, s_prime_port)) {
            ESP_LOGI(TAG, "sessione WireGuard con il broker pronta");
        }
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}

/* Stato per la pagina web: stesso snapshot del display, più rete e uptime. */
static void web_status_cb(web_status_t *o)
{
    display_data_t d;
    taskENTER_CRITICAL(&s_snap_lock);
    d = s_snap;
    taskEXIT_CRITICAL(&s_snap_lock);
    o->temp_c = d.temp_c;
    o->hum_pct = d.hum_pct;
    o->target_c = d.target_c;
    snprintf(o->mode, sizeof o->mode, "%s", d.mode ? d.mode : "");
    o->relay_on = d.relay_on;
    o->sensor_fault = d.sensor_fault;
    o->wifi_ok = wifi_manager_is_connected();
    o->mqtt_ok = mqtt_ha_is_connected();
    o->rssi = wifi_manager_rssi();
    o->ip[0] = '\0';
    wifi_manager_get_ip(o->ip, sizeof o->ip);
    o->uptime_s = (uint32_t)(now_ms() / 1000);
}

/* Pagina web: copia della configurazione attuale. */
static void web_cfg_get_cb(thermo_config_t *o)
{
    taskENTER_CRITICAL(&s_snap_lock);
    *o = s_cfg_snap;
    taskEXIT_CRITICAL(&s_snap_lock);
}

/* Pagina web: accoda la nuova configurazione (il controllo la applica entro pochi secondi). */
static bool web_cfg_set_cb(const thermo_config_t *n)
{
    return xQueueSend(s_web_cfg_queue, n, 0) == pdTRUE;
}

void app_main(void)
{
    esp_err_t nvs_err = nvs_flash_init();
    if (nvs_err == ESP_ERR_NVS_NO_FREE_PAGES || nvs_err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        nvs_err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(nvs_err);

    ESP_ERROR_CHECK(relay_init(RELAY_GPIO));   /* prima di tutto: parte sempre spento */

    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = I2C_SDA_GPIO,
        .scl_io_num = I2C_SCL_GPIO,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &bus));

    if (aht10_init(bus, &s_sensor) != ESP_OK) {
        ESP_LOGE(TAG, "AHT10 non risponde: si parte in stato di guasto sensore");
    }
    bool have_display = (display_init(bus) == ESP_OK);
    if (!have_display) {
        ESP_LOGE(TAG, "display non disponibile: il termostato funziona senza");
    }

    thermo_init(&s_thermo, now_ms());
    ESP_ERROR_CHECK(thermo_nvs_load(&s_thermo.cfg));
    s_cfg_snap = s_thermo.cfg;

    s_cmd_queue = xQueueCreate(8, sizeof(mqtt_ha_cmd_t));
    configASSERT(s_cmd_queue != NULL);
    s_web_cfg_queue = xQueueCreate(2, sizeof(thermo_config_t));
    configASSERT(s_web_cfg_queue != NULL);
    xTaskCreate(control_task, "control", 6144, NULL, 6, NULL);

    /* Rete e MQTT partono dopo il controllo e non lo possono bloccare. */
    net_settings_t net_def = {
        .wifi_ssid = CFG_WIFI_SSID,
        .wifi_pass = CFG_WIFI_PASSWORD,
        .mqtt_host = CFG_MQTT_HOST,
        .mqtt_port = CFG_MQTT_PORT,
        .mqtt_user = CFG_MQTT_USER,
        .mqtt_pass = CFG_MQTT_PASSWORD,
    };
    net_settings_t net;
    bool net_from_nvs = net_settings_load(&net, &net_def);
    ESP_LOGI(TAG, "impostazioni di rete da %s (ssid=%s broker=%s:%u)",
             net_from_nvs ? "NVS" : "config.h", net.wifi_ssid, net.mqtt_host,
             (unsigned)net.mqtt_port);

#if NETCFG_TEST
    {
        net_settings_t chk, empty, bad;
        memset(&empty, 0, sizeof empty);
        esp_err_t se = net_settings_save(&net);
        bool from = net_settings_load(&chk, &empty);
        bool same = from &&
                    strcmp(chk.wifi_ssid, net.wifi_ssid) == 0 &&
                    strcmp(chk.wifi_pass, net.wifi_pass) == 0 &&
                    strcmp(chk.mqtt_host, net.mqtt_host) == 0 &&
                    chk.mqtt_port == net.mqtt_port &&
                    strcmp(chk.mqtt_user, net.mqtt_user) == 0 &&
                    strcmp(chk.mqtt_pass, net.mqtt_pass) == 0;
        bad = net;
        bad.wifi_pass[0] = '\0';
        bool rej = net_settings_save(&bad) == ESP_ERR_INVALID_ARG;
        esp_err_t ce = net_settings_clear();
        bool gone = !net_settings_load(&chk, &empty);
        ESP_LOGW(TAG, "PROVA NVS rete: salva=%s rilettura=%s uguali=%s rifiuta_non_validi=%s azzera=%s",
                 esp_err_to_name(se), from ? "NVS" : "NO", same ? "SI" : "NO",
                 rej ? "SI" : "NO", (ce == ESP_OK && gone) ? "SI" : "NO");
    }
#endif

    wifi_manager_start(net.wifi_ssid, net.wifi_pass, CFG_AP_PASSWORD);
    tailscale_mgr_start();
    mqtt_ha_start(net.mqtt_host, net.mqtt_port, net.mqtt_user, net.mqtt_pass, s_cmd_queue);
    if (strncmp(net.mqtt_host, "100.", 4) == 0) {
        snprintf(s_prime_host, sizeof s_prime_host, "%s", net.mqtt_host);
        s_prime_port = net.mqtt_port;
        xTaskCreate(mqtt_prime_task, "mqtt_prime", 4096, NULL, 3, NULL);
    }
    web_ui_set_net(&net, net_from_nvs);
    esp_err_t web_err = web_ui_start(WEB_UI_DEFAULT_PORT, CFG_ADMIN_PASSWORD, web_status_cb, web_cfg_get_cb, web_cfg_set_cb);
    ESP_LOGI(TAG, "pagina web %s", web_err == ESP_OK ? "attiva" : "NON avviata");

    /* Interfaccia: qui il display puo' fallire senza toccare il controllo. */
    bool disp_ok = true;
    int sec = 0;
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        if (++sec % 10 == 0) {
            char ip[16];
            wifi_manager_get_ip(ip, sizeof ip);
            ESP_LOGI(TAG, "wifi=%s ip=%s rssi=%d mqtt=%s stack_min=%u",
                     wifi_manager_is_connected() ? "ok" : "NO", ip, wifi_manager_rssi(),
                     mqtt_ha_is_connected() ? "ok" : "NO",
                     (unsigned)uxTaskGetStackHighWaterMark(NULL));
        }
        if (!have_display) {
            continue;
        }
        display_data_t d;
        taskENTER_CRITICAL(&s_snap_lock);
        d = s_snap;
        taskEXIT_CRITICAL(&s_snap_lock);
        d.wifi_ok = wifi_manager_is_connected();
        d.mqtt_ok = mqtt_ha_is_connected();

        bool ok = display_update(&d);
        if (ok != disp_ok) {
            ESP_LOGW(TAG, "display %s", ok ? "di nuovo raggiungibile" : "NON raggiungibile");
            disp_ok = ok;
        }
    }
}
