#include "aht10.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#define AHT10_ADDR 0x38

static const char *TAG = "aht10";

esp_err_t aht10_init(i2c_master_bus_handle_t bus, aht10_t *out)
{
    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = AHT10_ADDR,
        .scl_speed_hz = 100000,
    };
    esp_err_t err = i2c_master_bus_add_device(bus, &cfg, &out->dev);
    if (err != ESP_OK) {
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(40));
    const uint8_t init_cmd[] = {0xE1, 0x08, 0x00};
    err = i2c_master_transmit(out->dev, init_cmd, sizeof(init_cmd), 100);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "init fallita: %s", esp_err_to_name(err));
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(20));
    return ESP_OK;
}

esp_err_t aht10_read(aht10_t *s, float *temp_c, float *hum_pct)
{
    const uint8_t cmd[] = {0xAC, 0x33, 0x00};
    esp_err_t err = i2c_master_transmit(s->dev, cmd, sizeof(cmd), 100);
    if (err != ESP_OK) {
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(90));
    uint8_t d[6];
    err = i2c_master_receive(s->dev, d, sizeof(d), 100);
    if (err != ESP_OK) {
        return err;
    }
    if (d[0] & 0x80) {
        return ESP_ERR_INVALID_STATE;  /* misura ancora in corso */
    }
    uint32_t raw_h = ((uint32_t)d[1] << 12) | ((uint32_t)d[2] << 4) | (d[3] >> 4);
    uint32_t raw_t = ((uint32_t)(d[3] & 0x0F) << 16) | ((uint32_t)d[4] << 8) | d[5];
    *hum_pct = raw_h * 100.0f / 1048576.0f;
    *temp_c = raw_t * 200.0f / 1048576.0f - 50.0f;
    return ESP_OK;
}
