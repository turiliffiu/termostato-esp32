#include "relay.h"
#include "driver/gpio.h"

#define RELAY_ACTIVE_LEVEL 1   /* come nel GOLD: HIGH = relè ON */

static int s_gpio = -1;
static bool s_on = false;

esp_err_t relay_init(int gpio_num)
{
    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << gpio_num,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&cfg);
    if (err != ESP_OK) {
        return err;
    }
    s_gpio = gpio_num;
    relay_set(false);   /* all'avvio la caldaia e' sempre spenta */
    return ESP_OK;
}

void relay_set(bool on)
{
    if (s_gpio < 0) {
        return;
    }
    gpio_set_level(s_gpio, on ? RELAY_ACTIVE_LEVEL : !RELAY_ACTIVE_LEVEL);
    s_on = on;
}

bool relay_get(void)
{
    return s_on;
}
