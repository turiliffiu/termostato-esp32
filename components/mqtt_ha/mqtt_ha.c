#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "mqtt_client.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "mqtt_ha.h"

#define DEV_ID        "termostato_esp32_001"
#define DISC          "homeassistant"
#define T_AVAIL       DEV_ID "/availability"
#define T_STATE       DEV_ID "/state"
#define T_CMD_MODE    DEV_ID "/cmd/mode"
#define T_CMD_PRESET  DEV_ID "/cmd/preset"
#define T_CMD_TARGET  DEV_ID "/cmd/target"

static const char *TAG = "mqtt_ha";
static const char *PRESETS[] = {"comfort", "eco", "manual"};

static esp_mqtt_client_handle_t s_client;
static QueueHandle_t s_queue;
static SemaphoreHandle_t s_mutex;
static TaskHandle_t s_pub_task;
static volatile bool s_connected;
static mqtt_ha_state_t s_state;
static bool s_have_state;

/* ---------- discovery ---------- */

static void add_device(cJSON *root)
{
    cJSON *dev = cJSON_AddObjectToObject(root, "device");
    cJSON *ids = cJSON_AddArrayToObject(dev, "identifiers");
    cJSON_AddItemToArray(ids, cJSON_CreateString(DEV_ID));
    cJSON_AddStringToObject(dev, "name", "Termostato ESP32");
    cJSON_AddStringToObject(dev, "model", "ESP32-S3 N16R8 + AHT10");
    cJSON_AddStringToObject(dev, "manufacturer", "Turiliffiu");
}

/* Prende possesso di root: lo completa, lo pubblica e lo libera. */
static void send_config(const char *component, const char *obj_id, cJSON *root)
{
    char topic[96];
    char uid[64];
    snprintf(topic, sizeof topic, DISC "/%s/" DEV_ID "_%s/config", component, obj_id);
    snprintf(uid, sizeof uid, DEV_ID "_%s", obj_id);
    cJSON_AddStringToObject(root, "unique_id", uid);
    cJSON_AddStringToObject(root, "availability_topic", T_AVAIL);
    add_device(root);
    char *s = cJSON_PrintUnformatted(root);
    if (s) {
        esp_mqtt_client_publish(s_client, topic, s, 0, 1, 1);
        cJSON_free(s);
    }
    cJSON_Delete(root);
}

static void send_sensor(const char *obj, const char *name, const char *tmpl,
                        const char *unit, const char *dclass, const char *ecat)
{
    cJSON *c = cJSON_CreateObject();
    cJSON_AddStringToObject(c, "name", name);
    cJSON_AddStringToObject(c, "state_topic", T_STATE);
    cJSON_AddStringToObject(c, "value_template", tmpl);
    cJSON_AddStringToObject(c, "unit_of_measurement", unit);
    cJSON_AddStringToObject(c, "device_class", dclass);
    cJSON_AddStringToObject(c, "state_class", "measurement");
    if (ecat) {
        cJSON_AddStringToObject(c, "entity_category", ecat);
    }
    send_config("sensor", obj, c);
}

static void send_binary(const char *obj, const char *name, const char *tmpl, const char *dclass)
{
    cJSON *c = cJSON_CreateObject();
    cJSON_AddStringToObject(c, "name", name);
    cJSON_AddStringToObject(c, "state_topic", T_STATE);
    cJSON_AddStringToObject(c, "value_template", tmpl);
    cJSON_AddStringToObject(c, "payload_on", "ON");
    cJSON_AddStringToObject(c, "payload_off", "OFF");
    cJSON_AddStringToObject(c, "device_class", dclass);
    send_config("binary_sensor", obj, c);
}

static void publish_discovery(void)
{
    cJSON *c = cJSON_CreateObject();
    cJSON_AddNullToObject(c, "name");   /* l'entita' principale prende il nome del dispositivo */
    cJSON_AddStringToObject(c, "current_temperature_topic", T_STATE);
    cJSON_AddStringToObject(c, "current_temperature_template", "{{ value_json.temperature }}");
    cJSON_AddStringToObject(c, "temperature_state_topic", T_STATE);
    cJSON_AddStringToObject(c, "temperature_state_template", "{{ value_json.target }}");
    cJSON_AddStringToObject(c, "temperature_command_topic", T_CMD_TARGET);
    cJSON_AddStringToObject(c, "mode_state_topic", T_STATE);
    cJSON_AddStringToObject(c, "mode_state_template", "{{ value_json.mode }}");
    cJSON_AddStringToObject(c, "mode_command_topic", T_CMD_MODE);
    const char *modes[] = {"off", "heat"};
    cJSON_AddItemToObject(c, "modes", cJSON_CreateStringArray(modes, 2));
    cJSON_AddStringToObject(c, "preset_mode_state_topic", T_STATE);
    cJSON_AddStringToObject(c, "preset_mode_value_template", "{{ value_json.preset }}");
    cJSON_AddStringToObject(c, "preset_mode_command_topic", T_CMD_PRESET);
    cJSON_AddItemToObject(c, "preset_modes", cJSON_CreateStringArray(PRESETS, 3));
    cJSON_AddStringToObject(c, "action_topic", T_STATE);
    cJSON_AddStringToObject(c, "action_template", "{{ value_json.action }}");
    cJSON_AddNumberToObject(c, "min_temp", 5);
    cJSON_AddNumberToObject(c, "max_temp", 30);
    cJSON_AddNumberToObject(c, "temp_step", 0.5);
    cJSON_AddNumberToObject(c, "precision", 0.1);
    cJSON_AddStringToObject(c, "temperature_unit", "C");
    send_config("climate", "climate", c);

    send_sensor("humidity", "Umidità", "{{ value_json.humidity }}", "%", "humidity", NULL);
    send_sensor("rssi", "Segnale WiFi", "{{ value_json.rssi }}", "dBm", "signal_strength", "diagnostic");
    send_binary("heating", "Caldaia", "{{ 'ON' if value_json.heating else 'OFF' }}", "heat");
    send_binary("fault", "Guasto sensore", "{{ 'ON' if value_json.fault else 'OFF' }}", "problem");
}

/* ---------- stato ---------- */

static void build_state(char *buf, size_t len, const mqtt_ha_state_t *s)
{
    char temp[16];
    if (s->temp_valid) {
        snprintf(temp, sizeof temp, "%.1f", s->temp_c);
    } else {
        strcpy(temp, "null");
    }
    int p = (s->preset >= 0 && s->preset <= 2) ? s->preset : 0;
    const char *action = !s->enabled ? "off" : (s->heating ? "heating" : "idle");
    snprintf(buf, len,
             "{\"temperature\":%s,\"humidity\":%.1f,\"target\":%.1f,\"mode\":\"%s\","
             "\"preset\":\"%s\",\"action\":\"%s\",\"heating\":%s,\"fault\":%s,\"rssi\":%d}",
             temp, s->hum_pct, s->target_c, s->enabled ? "heat" : "off",
             PRESETS[p], action, s->heating ? "true" : "false",
             s->fault ? "true" : "false", (s->rssi / 5) * 5);
}

static void pub_task(void *arg)
{
    (void)arg;
    char last[256] = "";
    char cur[256];
    int64_t last_pub_us = 0;
    while (1) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(5000));
        if (!s_connected) {
            last[0] = 0;   /* alla riconnessione ripubblica subito */
            continue;
        }
        mqtt_ha_state_t st;
        xSemaphoreTake(s_mutex, portMAX_DELAY);
        st = s_state;
        bool have = s_have_state;
        xSemaphoreGive(s_mutex);
        if (!have) {
            continue;
        }
        build_state(cur, sizeof cur, &st);
        int64_t now = esp_timer_get_time();
        if (strcmp(cur, last) != 0 || now - last_pub_us > 60 * 1000000LL) {
            esp_mqtt_client_publish(s_client, T_STATE, cur, 0, 0, 0);
            strcpy(last, cur);
            last_pub_us = now;
        }
    }
}

void mqtt_ha_publish_state(const mqtt_ha_state_t *s)
{
    if (!s_mutex) {
        return;
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    s_state = *s;
    s_have_state = true;
    xSemaphoreGive(s_mutex);
    if (s_pub_task) {
        xTaskNotifyGive(s_pub_task);
    }
}

bool mqtt_ha_is_connected(void)
{
    return s_connected;
}

/* ---------- comandi ---------- */

static bool topic_is(const esp_mqtt_event_handle_t e, const char *t)
{
    return e->topic_len == (int)strlen(t) && memcmp(e->topic, t, e->topic_len) == 0;
}

static void handle_data(esp_mqtt_event_handle_t e)
{
    if (e->current_data_offset != 0 || e->data_len != e->total_data_len ||
        e->data_len <= 0 || e->data_len > 15 || e->topic_len <= 0) {
        return;
    }
    char val[16];
    memcpy(val, e->data, e->data_len);
    val[e->data_len] = 0;

    mqtt_ha_cmd_t c = {0};
    bool ok = false;
    if (topic_is(e, T_CMD_MODE)) {
        c.type = MQTT_CMD_MODE;
        if (strcmp(val, "off") == 0) {
            c.value = 0;
            ok = true;
        } else if (strcmp(val, "heat") == 0) {
            c.value = 1;
            ok = true;
        }
    } else if (topic_is(e, T_CMD_PRESET)) {
        c.type = MQTT_CMD_PRESET;
        for (int i = 0; i < 3; i++) {
            if (strcmp(val, PRESETS[i]) == 0) {
                c.value = (float)i;
                ok = true;
            }
        }
    } else if (topic_is(e, T_CMD_TARGET)) {
        c.type = MQTT_CMD_TARGET;
        char *end = NULL;
        float v = strtof(val, &end);
        if (end != val && *end == 0 && isfinite(v)) {
            c.value = v;
            ok = true;
        }
    }
    if (ok && s_queue) {
        xQueueSend(s_queue, &c, 0);
        ESP_LOGI(TAG, "comando ricevuto (tipo %d, valore %.1f)", (int)c.type, (double)c.value);
    } else {
        ESP_LOGW(TAG, "comando non valido ignorato");
    }
}

/* ---------- eventi ---------- */

static void on_mqtt(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)base;
    esp_mqtt_event_handle_t e = (esp_mqtt_event_handle_t)data;
    switch ((esp_mqtt_event_id_t)id) {
    case MQTT_EVENT_CONNECTED:
        s_connected = true;
        ESP_LOGI(TAG, "connesso al broker");
        esp_mqtt_client_publish(s_client, T_AVAIL, "online", 0, 1, 1);
        publish_discovery();
        esp_mqtt_client_subscribe(s_client, T_CMD_MODE, 1);
        esp_mqtt_client_subscribe(s_client, T_CMD_PRESET, 1);
        esp_mqtt_client_subscribe(s_client, T_CMD_TARGET, 1);
        if (s_pub_task) {
            xTaskNotifyGive(s_pub_task);
        }
        break;
    case MQTT_EVENT_DISCONNECTED:
        s_connected = false;
        ESP_LOGW(TAG, "disconnesso dal broker");
        break;
    case MQTT_EVENT_DATA:
        handle_data(e);
        break;
    case MQTT_EVENT_ERROR:
        if (e->error_handle) {
            if (e->error_handle->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED) {
                ESP_LOGW(TAG, "broker ha rifiutato la connessione (codice %d)",
                         (int)e->error_handle->connect_return_code);
            } else if (e->error_handle->error_type == MQTT_ERROR_TYPE_TCP_TRANSPORT) {
                ESP_LOGW(TAG, "errore di rete verso il broker");
            }
        }
        break;
    default:
        break;
    }
}

esp_err_t mqtt_ha_start(const char *host, int port, const char *user,
                        const char *password, QueueHandle_t cmd_queue)
{
    s_queue = cmd_queue;
    s_mutex = xSemaphoreCreateMutex();
    if (!s_mutex) {
        return ESP_ERR_NO_MEM;
    }
    xTaskCreate(pub_task, "mqtt_pub", 4096, NULL, 4, &s_pub_task);

    char uri[96];
    snprintf(uri, sizeof uri, "mqtt://%s:%d", host, port);
    esp_mqtt_client_config_t cfg = {
        .broker.address.uri = uri,
        .credentials.client_id = DEV_ID,
        .credentials.username = (user && user[0]) ? user : NULL,
        .credentials.authentication.password = (password && password[0]) ? password : NULL,
        .session.keepalive = 30,
        .session.last_will = {
            .topic = T_AVAIL,
            .msg = "offline",
            .qos = 1,
            .retain = 1,
        },
        .network.reconnect_timeout_ms = 5000,
    };
    s_client = esp_mqtt_client_init(&cfg);
    if (!s_client) {
        return ESP_FAIL;
    }
    ESP_ERROR_CHECK(esp_mqtt_client_register_event(s_client, MQTT_EVENT_ANY, on_mqtt, NULL));
    ESP_LOGI(TAG, "avvio client MQTT verso %s:%d", host, port);
    return esp_mqtt_client_start(s_client);
}
