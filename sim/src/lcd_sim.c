/*
 * lcd_sim.c -- ST7789 驱动的 PC 实现
 *
 * 仿真里像素由 LVGL 的 Windows 后端直接画到窗口，
 * 所以 lcd 的绘制 / 刷新接口全部空转，只保留"尺寸"和"旋转"这两个
 * 上层真正会读的状态。
 */
#include "lcd.h"

#include <string.h>

#include "esp_log.h"

static const char *TAG = "lcd_sim";

#define SIM_LCD_SIZE 240

static int s_rotation;

esp_err_t lcd_init(void)
{
    ESP_LOGI(TAG, "LCD 初始化（仿真：由 LVGL Windows 后端出图）");
    return ESP_OK;
}

esp_err_t lcd_set_rotation(int rot)
{
    s_rotation = rot & 3;
    ESP_LOGI(TAG, "旋转 -> %d（%d°）", s_rotation, s_rotation * 90);
    return ESP_OK;
}

int lcd_width(void)
{
    return SIM_LCD_SIZE;
}

int lcd_height(void)
{
    return SIM_LCD_SIZE;
}

void lcd_clear(uint16_t color)
{
    (void)color;
}

void lcd_draw_pixel(int x, int y, uint16_t color)
{
    (void)x; (void)y; (void)color;
}

void lcd_fill_rect(int x, int y, int w, int h, uint16_t color)
{
    (void)x; (void)y; (void)w; (void)h; (void)color;
}

void lcd_draw_char(const lcd_font_t *font, int x, int y, char c, uint16_t fg, uint16_t bg)
{
    (void)font; (void)x; (void)y; (void)c; (void)fg; (void)bg;
}

int lcd_draw_text(const lcd_font_t *font, int x, int y, const char *s, uint16_t fg, uint16_t bg)
{
    (void)font; (void)x; (void)y; (void)fg; (void)bg;
    return s ? (int)strlen(s) * 8 : 0;
}

void lcd_draw_text_center(const lcd_font_t *font, int cx, int y, const char *s, uint16_t fg, uint16_t bg)
{
    (void)font; (void)cx; (void)y; (void)s; (void)fg; (void)bg;
}

esp_err_t lcd_flush(void)
{
    return ESP_OK;
}

esp_err_t lcd_flush_area(int x1, int y1, int x2, int y2, const uint16_t *pixels)
{
    (void)x1; (void)y1; (void)x2; (void)y2; (void)pixels;
    return ESP_OK;
}

esp_err_t lcd_flush_area_rgb8888(int x1, int y1, int x2, int y2, const uint32_t *pixels)
{
    (void)x1; (void)y1; (void)x2; (void)y2; (void)pixels;
    return ESP_OK;
}