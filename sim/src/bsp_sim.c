/*
 * bsp_sim.c -- 板级支持的 PC 实现
 *
 * 实机 bsp 管引脚 / SPI / 背光 PWM；仿真里只有"背光"是有视觉意义的，
 * 用 LVGL 顶层上的一张黑色遮罩模拟亮度：亮度 100 = 全透明，0 = 全黑。
 * 这样"息屏 / 唤醒 / 亮度调节"在窗口里看得见。
 */
#include "bsp.h"

#include "esp_log.h"
#include "lvgl.h"

static const char *TAG = "bsp_sim";

static lv_obj_t *s_dim;          /* 顶层黑色遮罩 */
static uint8_t s_percent = 100;  /* 当前亮度 */

static void dim_apply(void)
{
    if (s_dim == NULL) {
        return;
    }
    /* opa: 0 = 完全透明（最亮），255 = 全黑（息屏） */
    lv_obj_set_style_bg_opa(s_dim, (lv_opa_t)(255u - (uint32_t)s_percent * 255u / 100u), 0);
}

esp_err_t bsp_init(void)
{
    ESP_LOGI(TAG, "板级初始化（仿真：无 SPI / 无 GPIO）");
    return ESP_OK;
}

esp_err_t bsp_lcd_add_device(spi_device_handle_t *out_dev)
{
    if (out_dev) {
        *out_dev = NULL;
    }
    return ESP_OK;
}

void bsp_lcd_dc(bool data)
{
    (void)data;
}

void bsp_lcd_reset(void)
{
}

void bsp_fan_set(uint8_t percent)
{
    if (percent > 100) percent = 100;
    ESP_LOGI(TAG, "风扇 PWM=%u%%（仿真）", (unsigned)percent);
}

void bsp_backlight(bool on)
{
    s_percent = on ? 100 : 0;
    dim_apply();
}

void bsp_backlight_set(uint8_t percent)
{
    if (percent > 100) {
        percent = 100;
    }
    s_percent = percent;

    /* 第一次调用时 LVGL 已初始化，遮罩挂顶层，不拦截输入 */
    if (s_dim == NULL && lv_display_get_default() != NULL) {
        s_dim = lv_obj_create(lv_layer_top());
        lv_obj_remove_style_all(s_dim);
        lv_obj_set_size(s_dim, LV_PCT(100), LV_PCT(100));
        lv_obj_set_style_bg_color(s_dim, lv_color_black(), 0);
        lv_obj_clear_flag(s_dim, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(s_dim, LV_OBJ_FLAG_IGNORE_LAYOUT);
    }
    dim_apply();
}