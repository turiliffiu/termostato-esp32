#include "display.h"
#include <stdio.h>
#include "esp_check.h"
#include "esp_log.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_lvgl_port.h"
#include "lvgl.h"

#define LCD_H_RES    128
#define LCD_V_RES    64
#define LCD_I2C_ADDR 0x3C

static const char *TAG = "display";

static i2c_master_bus_handle_t s_bus;
static lv_obj_t *s_lbl_mode;
static lv_obj_t *s_lbl_relay;
static lv_obj_t *s_lbl_temp;
static lv_obj_t *s_lbl_hum;
static lv_obj_t *s_lbl_target;
static lv_obj_t *s_lbl_alarm;
static lv_obj_t *s_lbl_net;

static lv_obj_t *make_label(lv_obj_t *scr, const lv_font_t *font,
                            lv_align_t align, int x, int y)
{
    lv_obj_t *l = lv_label_create(scr);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_align(l, align, x, y);
    lv_label_set_text(l, "");
    return l;
}

esp_err_t display_init(i2c_master_bus_handle_t bus)
{
    s_bus = bus;
    esp_lcd_panel_io_handle_t io_handle = NULL;
    esp_lcd_panel_io_i2c_config_t io_config = {
        .dev_addr = LCD_I2C_ADDR,
        .scl_speed_hz = 400000,
        .control_phase_bytes = 1,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .dc_bit_offset = 6,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_i2c(bus, &io_config, &io_handle), TAG, "panel io");

    esp_lcd_panel_handle_t panel = NULL;
    esp_lcd_panel_ssd1306_config_t ssd_cfg = { .height = LCD_V_RES };
    esp_lcd_panel_dev_config_t panel_cfg = {
        .bits_per_pixel = 1,
        .reset_gpio_num = -1,
        .vendor_config = &ssd_cfg,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_ssd1306(io_handle, &panel_cfg, &panel), TAG, "panel");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(panel), TAG, "reset");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(panel), TAG, "init");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(panel, true), TAG, "on");

    const lvgl_port_cfg_t lvgl_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    ESP_RETURN_ON_ERROR(lvgl_port_init(&lvgl_cfg), TAG, "lvgl init");

    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle = io_handle,
        .panel_handle = panel,
        .buffer_size = LCD_H_RES * LCD_V_RES,
        .double_buffer = true,
        .hres = LCD_H_RES,
        .vres = LCD_V_RES,
        .monochrome = true,
        .rotation = {
            .swap_xy = false,
            .mirror_x = false,
            .mirror_y = false,
        },
    };
    lv_disp_t *disp = lvgl_port_add_disp(&disp_cfg);
    ESP_RETURN_ON_FALSE(disp, ESP_FAIL, TAG, "add disp");
    lv_disp_set_rotation(disp, LV_DISP_ROT_NONE);

    if (lvgl_port_lock(0)) {
        lv_obj_t *scr = lv_disp_get_scr_act(disp);
        s_lbl_mode   = make_label(scr, &lv_font_unscii_8,  LV_ALIGN_TOP_LEFT,     0,  0);
        s_lbl_relay  = make_label(scr, &lv_font_unscii_8,  LV_ALIGN_TOP_RIGHT,    0,  0);
        s_lbl_temp   = make_label(scr, &lv_font_unscii_16, LV_ALIGN_TOP_LEFT,     0, 16);
        s_lbl_hum    = make_label(scr, &lv_font_unscii_8,  LV_ALIGN_TOP_RIGHT,    0, 20);
        s_lbl_target = make_label(scr, &lv_font_unscii_8,  LV_ALIGN_BOTTOM_LEFT,  0,  0);
        s_lbl_alarm  = make_label(scr, &lv_font_unscii_8,  LV_ALIGN_TOP_LEFT,     0, 34);
        s_lbl_net    = make_label(scr, &lv_font_unscii_8,  LV_ALIGN_TOP_LEFT,     0, 44);
        lvgl_port_unlock();
    }
    ESP_LOGI(TAG, "display pronto");
    return ESP_OK;
}

bool display_update(const display_data_t *d)
{
    char buf[24];
    /* Se il display non risponde sul bus non si tocca LVGL: un flush fallito
     * lo bloccherebbe in attesa infinita. */
    if (i2c_master_probe(s_bus, LCD_I2C_ADDR, 50) != ESP_OK) {
        return false;
    }
    if (!lvgl_port_lock(200)) {
        return false;
    }
    lv_label_set_text(s_lbl_mode, d->mode ? d->mode : "");
    lv_label_set_text(s_lbl_relay, d->relay_on ? "CALD ON" : "CALD OFF");
    if (d->sensor_fault) {
        lv_label_set_text(s_lbl_temp, "--.- C");
        lv_label_set_text(s_lbl_hum, "--%");
        lv_label_set_text(s_lbl_alarm, "! SENSORE GUASTO");
    } else {
        snprintf(buf, sizeof(buf), "%.1f C", d->temp_c);
        lv_label_set_text(s_lbl_temp, buf);
        snprintf(buf, sizeof(buf), "%.0f%%", d->hum_pct);
        lv_label_set_text(s_lbl_hum, buf);
        lv_label_set_text(s_lbl_alarm, "");
    }
    snprintf(buf, sizeof(buf), "WiFi:%s MQTT:%s",
             d->wifi_ok ? "ok" : "NO", d->mqtt_ok ? "ok" : "NO");
    lv_label_set_text(s_lbl_net, buf);
    snprintf(buf, sizeof(buf), "Target %.1f C", d->target_c);
    lv_label_set_text(s_lbl_target, buf);
    lvgl_port_unlock();
    return true;
}
