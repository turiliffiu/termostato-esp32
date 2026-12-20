// Prova: AHT10 + display OLED sullo stesso bus I2C
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "aht10.h"
#include "display.h"

#define I2C_SDA_GPIO 8
#define I2C_SCL_GPIO 9

static const char *TAG = "termostato";

void app_main(void)
{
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

    aht10_t sensor;
    ESP_ERROR_CHECK(aht10_init(bus, &sensor));
    ESP_ERROR_CHECK(display_init(bus));

    while (1) {
        float t, h;
        esp_err_t err = aht10_read(&sensor, &t, &h);
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "temperatura %.1f C, umidita %.1f %%", t, h);
            /* modalita, target e rele sono segnaposto: la logica arriva dopo */
            display_data_t d = {
                .temp_c = t,
                .hum_pct = h,
                .target_c = 21.0f,
                .mode = "COMFORT",
                .relay_on = false,
            };
            display_update(&d);
        } else {
            ESP_LOGW(TAG, "lettura fallita: %s", esp_err_to_name(err));
        }
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}
