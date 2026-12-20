// Termostato: il controllo (sensore -> logica -> relè) e' separato dall'interfaccia (display)
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_task_wdt.h"
#include "nvs_flash.h"
#include "aht10.h"
#include "display.h"
#include "relay.h"
#include "thermostat.h"
#include "thermostat_nvs.h"
#include "wifi_manager.h"
#include "config.h"

#define I2C_SDA_GPIO      8
#define I2C_SCL_GPIO      9
#define RELAY_GPIO        4
#define CONTROL_PERIOD_MS 2000

/* 1 = prova su banco: target = temperatura iniziale + 0.5, isteresi 0.2,
 * timeout sensore 60 s. Mettere 0 per il funzionamento reale. */
#define THERMO_HW_TEST 0

static const char *TAG = "termostato";
static thermostat_t s_thermo;
static aht10_t s_sensor;
static display_data_t s_snap;
static portMUX_TYPE s_snap_lock = portMUX_INITIALIZER_UNLOCKED;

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

static void control_task(void *arg)
{
    (void)arg;
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));   /* se si blocca: riavvio, relè OFF */

    float last_t = 0, last_h = 0;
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
        };
        taskENTER_CRITICAL(&s_snap_lock);
        s_snap = d;
        taskEXIT_CRITICAL(&s_snap_lock);

        vTaskDelay(pdMS_TO_TICKS(CONTROL_PERIOD_MS));
    }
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

    xTaskCreate(control_task, "control", 4096, NULL, 6, NULL);

    /* Il WiFi parte dopo il controllo e non lo puo' bloccare. */
    wifi_manager_start(CFG_WIFI_SSID, CFG_WIFI_PASSWORD);

    /* Interfaccia: qui il display puo' fallire senza toccare il controllo. */
    bool disp_ok = true;
    int sec = 0;
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        if (++sec % 10 == 0) {
            char ip[16];
            wifi_manager_get_ip(ip, sizeof ip);
            ESP_LOGI(TAG, "wifi=%s ip=%s rssi=%d",
                     wifi_manager_is_connected() ? "ok" : "NO", ip, wifi_manager_rssi());
        }
        if (!have_display) {
            continue;
        }
        display_data_t d;
        taskENTER_CRITICAL(&s_snap_lock);
        d = s_snap;
        taskEXIT_CRITICAL(&s_snap_lock);

        bool ok = display_update(&d);
        if (ok != disp_ok) {
            ESP_LOGW(TAG, "display %s", ok ? "di nuovo raggiungibile" : "NON raggiungibile");
            disp_ok = ok;
        }
    }
}
