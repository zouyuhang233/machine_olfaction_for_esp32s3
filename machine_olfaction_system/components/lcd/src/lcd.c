/*
 * lcd.c -- ST7789 1.54" 240x240 SPI DMA driver (RGB565)
 *
 * 性能优化：
 *   1. 单窗口块传输：整个刷新矩形只发 1 次 CASET/RASET/RAMWR，不再逐行重启事务
 *   2. 双缓冲异步 DMA 流水线：CPU 转换下一块像素的同时 SPI DMA 后台发送上一块
 *   3. 零除法 4x4 Bayer 有序抖动：XRGB8888 -> 大端 RGB565 纯位运算，暗部渐变无色带
 *   4. 开屏前先用 DMA 极速清黑 GRAM，彻底消除上电瞬间随机雪花闪烁
 *   5. 传统 s_fb 改为按需延迟分配，LVGL 路径零浪费 115 KB 内存
 */
#include "lcd.h"

#include <stdlib.h>
#include <string.h>

#include "bsp.h"
#include "board_pins.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "lcd";

/* ST7789 MADCTL: 0, 90, 180, 270 degrees. The panel is square. */
static const uint8_t s_madctl[4] = {0x00, 0x60, 0xC0, 0xA0};
/* This YW-T114 panel exposes a native 240x240 window; do not shift it. */
static const int16_t s_xoff_table[4] = {0, 0, 0, 0};
static const int16_t s_yoff_table[4] = {0, 0, 0, 0};

#define LCD_DMA_PREF_LINES     16
#define LCD_DMA_FALLBACK_LINES 8

static spi_device_handle_t s_dev;
static SemaphoreHandle_t s_spi_mutex;
static uint16_t *s_fb;
static uint16_t *s_dma_buf[2];
static size_t s_dma_buf_pixels;
static int s_w = BOARD_LCD_WIDTH;
static int s_h = BOARD_LCD_HEIGHT;
static int s_rot;
static int s_xoff;
static int s_yoff;
static bool s_inited;

/* 4x4 Bayer 有序抖动矩阵（0..15） */
static const uint8_t s_bayer4[4][4] = {
    { 0,  8,  2, 10},
    {12,  4, 14,  6},
    { 3, 11,  1,  9},
    {15,  7, 13,  5},
};

/* 调用方必须已持有 SPI 总线（spi_device_acquire_bus） */
static void lcd_cmd_locked(uint8_t cmd)
{
    spi_transaction_t t = {
        .flags = SPI_TRANS_USE_TXDATA,
        .length = 8,
        .tx_data = {cmd, 0, 0, 0},
    };
    bsp_lcd_dc(false);
    ESP_ERROR_CHECK(spi_device_polling_transmit(s_dev, &t));
}

static void lcd_data_locked(const uint8_t *buf, size_t len)
{
    if (len == 0) return;
    bsp_lcd_dc(true);
    if (len <= 4) {
        spi_transaction_t t = {
            .flags = SPI_TRANS_USE_TXDATA,
            .length = len * 8,
        };
        memcpy(t.tx_data, buf, len);
        ESP_ERROR_CHECK(spi_device_polling_transmit(s_dev, &t));
        return;
    }
    spi_transaction_t t = {
        .length = len * 8,
        .tx_buffer = buf,
    };
    ESP_ERROR_CHECK(spi_device_polling_transmit(s_dev, &t));
}

static void lcd_cmd_data_locked(uint8_t cmd, const uint8_t *data, size_t len)
{
    lcd_cmd_locked(cmd);
    lcd_data_locked(data, len);
}

static void lcd_set_window_locked(int x0, int y0, int x1, int y1)
{
    x0 += s_xoff;
    x1 += s_xoff;
    y0 += s_yoff;
    y1 += s_yoff;
    const uint8_t caset[4] = {
        (uint8_t)(x0 >> 8), (uint8_t)x0,
        (uint8_t)(x1 >> 8), (uint8_t)x1,
    };
    const uint8_t raset[4] = {
        (uint8_t)(y0 >> 8), (uint8_t)y0,
        (uint8_t)(y1 >> 8), (uint8_t)y1,
    };
    lcd_cmd_data_locked(0x2A, caset, 4);
    lcd_cmd_data_locked(0x2B, raset, 4);
}

static inline uint16_t swap_be16(uint16_t c)
{
    return (uint16_t)((c >> 8) | (c << 8));
}

/* 零除法、零乘法快速 Bayer 抖动转大端 RGB565 */
static inline uint16_t pack_xrgb8888_dither_be(uint32_t v, uint8_t d)
{
    uint32_t r = ((v >> 16) & 0xFFu) + (uint32_t)(d >> 1);
    uint32_t g = ((v >> 8)  & 0xFFu) + (uint32_t)(d >> 2);
    uint32_t b = (v & 0xFFu)         + (uint32_t)(d >> 1);
    if (r > 255u) r = 255u;
    if (g > 255u) g = 255u;
    if (b > 255u) b = 255u;
    uint16_t c = (uint16_t)(((r & 0xF8u) << 8) | ((g & 0xFCu) << 3) | (b >> 3));
    return swap_be16(c);
}

/* 使用单块 DMA 缓冲快速将整屏 GRAM 填为纯色（开屏前消雪花用） */
static void lcd_fill_screen_color_locked(uint16_t rgb565)
{
    if (s_dma_buf[0] == NULL || s_dma_buf_pixels == 0) return;

    const uint16_t be = swap_be16(rgb565);
    const size_t total_px = (size_t)BOARD_LCD_WIDTH * BOARD_LCD_HEIGHT;
    const size_t fill_px = s_dma_buf_pixels < total_px ? s_dma_buf_pixels : total_px;
    if (be == 0) {
        memset(s_dma_buf[0], 0, fill_px * sizeof(uint16_t));
    } else {
        for (size_t i = 0; i < fill_px; i++) s_dma_buf[0][i] = be;
    }

    lcd_set_window_locked(0, 0, BOARD_LCD_WIDTH - 1, BOARD_LCD_HEIGHT - 1);
    lcd_cmd_locked(0x2C);
    bsp_lcd_dc(true);

    size_t remain = total_px;
    while (remain > 0) {
        size_t chunk = remain < fill_px ? remain : fill_px;
        remain -= chunk;
        spi_transaction_t t = {
            .flags = remain > 0 ? SPI_TRANS_CS_KEEP_ACTIVE : 0,
            .length = chunk * 16,
            .tx_buffer = s_dma_buf[0],
        };
        ESP_ERROR_CHECK(spi_device_polling_transmit(s_dev, &t));
    }
}

static void lcd_init_sequence(void)
{
    static const uint8_t colmod[] = {0x55};
    static const uint8_t porctrl[] = {0x0C, 0x0C, 0x00, 0x33, 0x33};
    static const uint8_t gctrl[] = {0x35};
    static const uint8_t vcoms[] = {0x19};
    static const uint8_t lcmctrl[] = {0x2C};
    static const uint8_t vdvrvhen[] = {0x01};
    static const uint8_t vrhs[] = {0x12};
    static const uint8_t vdvs[] = {0x20};
    static const uint8_t frctrl2[] = {0x0F}; /* 60 Hz 面板内部刷新率 */
    static const uint8_t pwctrl1[] = {0xA4, 0xA1};
    static const uint8_t gamma_p[] = {0xD0, 0x04, 0x0D, 0x11, 0x13, 0x2B, 0x3F, 0x54,
                                      0x4C, 0x18, 0x0D, 0x0B, 0x1F, 0x23};
    static const uint8_t gamma_n[] = {0xD0, 0x04, 0x0C, 0x11, 0x13, 0x2C, 0x3F, 0x44,
                                      0x51, 0x2F, 0x1F, 0x1F, 0x20, 0x23};

    ESP_ERROR_CHECK(spi_device_acquire_bus(s_dev, portMAX_DELAY));
    lcd_cmd_locked(0x01);
    spi_device_release_bus(s_dev);
    vTaskDelay(pdMS_TO_TICKS(120));

    ESP_ERROR_CHECK(spi_device_acquire_bus(s_dev, portMAX_DELAY));
    lcd_cmd_locked(0x11);
    spi_device_release_bus(s_dev);
    vTaskDelay(pdMS_TO_TICKS(120));

    ESP_ERROR_CHECK(spi_device_acquire_bus(s_dev, portMAX_DELAY));
    lcd_cmd_data_locked(0x3A, colmod, sizeof(colmod));
    lcd_cmd_data_locked(0x36, &s_madctl[0], 1);
    lcd_cmd_data_locked(0xB2, porctrl, sizeof(porctrl));
    lcd_cmd_data_locked(0xB7, gctrl, sizeof(gctrl));
    lcd_cmd_data_locked(0xBB, vcoms, sizeof(vcoms));
    lcd_cmd_data_locked(0xC0, lcmctrl, sizeof(lcmctrl));
    lcd_cmd_data_locked(0xC2, vdvrvhen, sizeof(vdvrvhen));
    lcd_cmd_data_locked(0xC3, vrhs, sizeof(vrhs));
    lcd_cmd_data_locked(0xC4, vdvs, sizeof(vdvs));
    lcd_cmd_data_locked(0xC6, frctrl2, sizeof(frctrl2));
    lcd_cmd_data_locked(0xD0, pwctrl1, sizeof(pwctrl1));
    lcd_cmd_data_locked(0xE0, gamma_p, sizeof(gamma_p));
    lcd_cmd_data_locked(0xE1, gamma_n, sizeof(gamma_n));
    lcd_cmd_locked(0x21);
    lcd_cmd_locked(0x13);
    /* 点亮显示前先清黑整屏 GRAM，避免开背光瞬间闪随机雪花 */
    lcd_fill_screen_color_locked(LCD_BLACK);
    lcd_cmd_locked(0x29);
    spi_device_release_bus(s_dev);
    vTaskDelay(pdMS_TO_TICKS(20));
}

static esp_err_t lcd_alloc_dma_buffers(void)
{
    const int candidates[2] = {LCD_DMA_PREF_LINES, LCD_DMA_FALLBACK_LINES};
    for (int i = 0; i < 2; i++) {
        const size_t px = (size_t)BOARD_LCD_WIDTH * (size_t)candidates[i];
        const size_t bytes = px * sizeof(uint16_t);
        uint16_t *b0 = heap_caps_malloc(bytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
        uint16_t *b1 = heap_caps_malloc(bytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
        if (b0 != NULL && b1 != NULL) {
            s_dma_buf[0] = b0;
            s_dma_buf[1] = b1;
            s_dma_buf_pixels = px;
            return ESP_OK;
        }
        if (b0 != NULL) heap_caps_free(b0);
        if (b1 != NULL) heap_caps_free(b1);
    }
    return ESP_ERR_NO_MEM;
}

static bool lcd_ensure_fb(void)
{
    if (s_fb != NULL) return true;
    s_fb = (uint16_t *)malloc((size_t)BOARD_LCD_WIDTH * BOARD_LCD_HEIGHT * sizeof(uint16_t));
    if (s_fb != NULL) {
        memset(s_fb, 0, (size_t)BOARD_LCD_WIDTH * BOARD_LCD_HEIGHT * sizeof(uint16_t));
    }
    return s_fb != NULL;
}

esp_err_t lcd_init(void)
{
    if (s_inited) return ESP_OK;
    s_spi_mutex = xSemaphoreCreateMutex();
    if (s_spi_mutex == NULL) {
        ESP_LOGE(TAG, "SPI 互斥锁创建失败");
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = bsp_lcd_add_device(&s_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "挂 SPI 设备失败: %s", esp_err_to_name(err));
        return err;
    }

    err = lcd_alloc_dma_buffers();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "DMA 传输缓冲分配失败");
        return err;
    }

    s_rot = 0;
    s_xoff = s_xoff_table[0];
    s_yoff = s_yoff_table[0];
    s_w = BOARD_LCD_WIDTH;
    s_h = BOARD_LCD_HEIGHT;

    bsp_lcd_reset();
    lcd_init_sequence();
    s_inited = true;
    ESP_LOGI(TAG, "ST7789 就绪: 240x240 RGB565, DMA 双缓冲 2x%u B (%u 行)",
             (unsigned)(s_dma_buf_pixels * sizeof(uint16_t)),
             (unsigned)(s_dma_buf_pixels / BOARD_LCD_WIDTH));
    return ESP_OK;
}

esp_err_t lcd_set_rotation(int rot)
{
    if (!s_inited) return ESP_ERR_INVALID_STATE;
    rot &= 3;
    xSemaphoreTake(s_spi_mutex, portMAX_DELAY);
    ESP_ERROR_CHECK(spi_device_acquire_bus(s_dev, portMAX_DELAY));
    lcd_cmd_data_locked(0x36, &s_madctl[rot], 1);
    spi_device_release_bus(s_dev);
    s_rot = rot;
    s_xoff = s_xoff_table[rot];
    s_yoff = s_yoff_table[rot];
    s_w = BOARD_LCD_WIDTH;
    s_h = BOARD_LCD_HEIGHT;
    xSemaphoreGive(s_spi_mutex);
    ESP_LOGI(TAG, "旋转 %d: %dx%d, MADCTL=0x%02X, offset=(%d,%d)",
             s_rot, s_w, s_h, s_madctl[rot], s_xoff, s_yoff);
    return ESP_OK;
}

int lcd_width(void) { return s_w; }
int lcd_height(void) { return s_h; }

void lcd_draw_pixel(int x, int y, uint16_t color)
{
    if (x < 0 || x >= s_w || y < 0 || y >= s_h) return;
    if (!lcd_ensure_fb()) return;
    s_fb[(size_t)y * s_w + x] = color;
}

void lcd_clear(uint16_t color)
{
    if (!lcd_ensure_fb()) return;
    for (size_t i = 0; i < (size_t)s_w * s_h; i++) s_fb[i] = color;
}

void lcd_fill_rect(int x, int y, int w, int h, uint16_t color)
{
    for (int j = 0; j < h; j++) {
        for (int i = 0; i < w; i++) lcd_draw_pixel(x + i, y + j, color);
    }
}

void lcd_draw_char(const lcd_font_t *font, int x, int y, char c, uint16_t fg, uint16_t bg)
{
    if (font == NULL) return;
    const uint8_t *glyph = font_glyph(font, c);
    for (int row = 0; row < font->h; row++) {
        uint8_t bits = glyph[row];
        for (int col = 0; col < font->w; col++) {
            bool on = (bits >> (7 - col)) & 1;
            lcd_draw_pixel(x + col, y + row, on ? fg : bg);
        }
    }
}

int lcd_draw_text(const lcd_font_t *font, int x, int y, const char *s, uint16_t fg, uint16_t bg)
{
    if (font == NULL || s == NULL) return 0;
    int cx = x;
    for (const char *p = s; *p != '\0'; p++) {
        lcd_draw_char(font, cx, y, *p, fg, bg);
        cx += font->advance;
    }
    return cx - x;
}

void lcd_draw_text_center(const lcd_font_t *font, int cx, int y, const char *s, uint16_t fg, uint16_t bg)
{
    if (font == NULL || s == NULL) return;
    int w = (int)strlen(s) * font->advance;
    lcd_draw_text(font, cx - w / 2, y, s, fg, bg);
}

esp_err_t lcd_flush(void)
{
    if (!s_inited || s_fb == NULL) return ESP_ERR_INVALID_STATE;
    return lcd_flush_area(0, 0, s_w - 1, s_h - 1, s_fb);
}

esp_err_t lcd_flush_area(int x1, int y1, int x2, int y2, const uint16_t *pixels)
{
    if (!s_inited) return ESP_ERR_INVALID_STATE;
    if (pixels == NULL) return ESP_ERR_INVALID_ARG;
    if (x1 < 0) x1 = 0;
    if (y1 < 0) y1 = 0;
    if (x2 >= s_w) x2 = s_w - 1;
    if (y2 >= s_h) y2 = s_h - 1;
    if (x1 > x2 || y1 > y2) return ESP_ERR_INVALID_ARG;

    const int w = x2 - x1 + 1;
    const int total_h = y2 - y1 + 1;
    int max_lines = (int)(s_dma_buf_pixels / (size_t)w);
    if (max_lines < 1) max_lines = 1;

    xSemaphoreTake(s_spi_mutex, portMAX_DELAY);
    ESP_ERROR_CHECK(spi_device_acquire_bus(s_dev, portMAX_DELAY));
    lcd_set_window_locked(x1, y1, x2, y2);
    lcd_cmd_locked(0x2C);
    bsp_lcd_dc(true);

    spi_transaction_t trans[2];
    memset(trans, 0, sizeof(trans));
    int buf_idx = 0;
    bool in_flight = false;

    for (int row = 0; row < total_h;) {
        int lines = total_h - row;
        if (lines > max_lines) lines = max_lines;
        const size_t count = (size_t)w * (size_t)lines;
        const uint16_t *src = pixels + (size_t)row * (size_t)w;
        uint16_t *dst = s_dma_buf[buf_idx];

        /* CPU 转换当前 chunk，同时另一块 DMA 缓冲正在硬件后台发送 */
        for (size_t i = 0; i < count; i++) {
            dst[i] = swap_be16(src[i]);
        }

        if (in_flight) {
            spi_transaction_t *ret = NULL;
            ESP_ERROR_CHECK(spi_device_get_trans_result(s_dev, &ret, portMAX_DELAY));
        }

        row += lines;
        spi_transaction_t *t = &trans[buf_idx];
        memset(t, 0, sizeof(*t));
        t->flags = (row < total_h) ? SPI_TRANS_CS_KEEP_ACTIVE : 0;
        t->length = count * 16;
        t->tx_buffer = dst;
        ESP_ERROR_CHECK(spi_device_queue_trans(s_dev, t, portMAX_DELAY));
        in_flight = true;
        buf_idx ^= 1;
    }

    if (in_flight) {
        spi_transaction_t *ret = NULL;
        ESP_ERROR_CHECK(spi_device_get_trans_result(s_dev, &ret, portMAX_DELAY));
    }

    spi_device_release_bus(s_dev);
    xSemaphoreGive(s_spi_mutex);
    return ESP_OK;
}

esp_err_t lcd_flush_area_rgb8888(int x1, int y1, int x2, int y2, const uint32_t *pixels)
{
    if (!s_inited) return ESP_ERR_INVALID_STATE;
    if (pixels == NULL) return ESP_ERR_INVALID_ARG;
    if (x1 < 0) x1 = 0;
    if (y1 < 0) y1 = 0;
    if (x2 >= s_w) x2 = s_w - 1;
    if (y2 >= s_h) y2 = s_h - 1;
    if (x1 > x2 || y1 > y2) return ESP_ERR_INVALID_ARG;

    const int w = x2 - x1 + 1;
    const int total_h = y2 - y1 + 1;
    int max_lines = (int)(s_dma_buf_pixels / (size_t)w);
    if (max_lines < 1) max_lines = 1;

    xSemaphoreTake(s_spi_mutex, portMAX_DELAY);
    ESP_ERROR_CHECK(spi_device_acquire_bus(s_dev, portMAX_DELAY));
    lcd_set_window_locked(x1, y1, x2, y2);
    lcd_cmd_locked(0x2C);
    bsp_lcd_dc(true);

    spi_transaction_t trans[2];
    memset(trans, 0, sizeof(trans));
    int buf_idx = 0;
    bool in_flight = false;

    for (int row = 0; row < total_h;) {
        int lines = total_h - row;
        if (lines > max_lines) lines = max_lines;

        uint16_t *dst = s_dma_buf[buf_idx];
        for (int ly = 0; ly < lines; ly++) {
            const int abs_y = y1 + row + ly;
            const uint8_t *bayer_row = s_bayer4[abs_y & 3];
            const uint32_t *src = pixels + (size_t)(row + ly) * (size_t)w;
            uint16_t *out = dst + (size_t)ly * (size_t)w;
            int abs_x = x1;
            for (int x = 0; x < w; x++, abs_x++) {
                out[x] = pack_xrgb8888_dither_be(src[x], bayer_row[abs_x & 3]);
            }
        }

        /* 回收上一块正在 DMA 发送的缓冲 */
        if (in_flight) {
            spi_transaction_t *ret = NULL;
            ESP_ERROR_CHECK(spi_device_get_trans_result(s_dev, &ret, portMAX_DELAY));
        }

        row += lines;
        spi_transaction_t *t = &trans[buf_idx];
        memset(t, 0, sizeof(*t));
        t->flags = (row < total_h) ? SPI_TRANS_CS_KEEP_ACTIVE : 0;
        t->length = (size_t)w * (size_t)lines * 16;
        t->tx_buffer = dst;
        ESP_ERROR_CHECK(spi_device_queue_trans(s_dev, t, portMAX_DELAY));
        in_flight = true;
        buf_idx ^= 1;
    }

    if (in_flight) {
        spi_transaction_t *ret = NULL;
        ESP_ERROR_CHECK(spi_device_get_trans_result(s_dev, &ret, portMAX_DELAY));
    }

    spi_device_release_bus(s_dev);
    xSemaphoreGive(s_spi_mutex);
    return ESP_OK;
}
