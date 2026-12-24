/*
 * app_main.c -- 应用入口
 *
 * 初始化顺序：板级 → 设置(NVS) → 屏 → LVGL 移植 → 服务层 → UI → 启动 LVGL 任务
 */
#include "bsp.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lcd.h"
#include "lvgl_port.h"
#include "services.h"
#include "settings_store.h"
#include "app_ui.h"
#include "cmd.h"

static const char *TAG = "app";

void app_main(void)
{
    ESP_ERROR_CHECK(bsp_init());
    ESP_ERROR_CHECK(settings_store_init());

    ESP_ERROR_CHECK(lcd_init());
    ESP_ERROR_CHECK(lcd_set_rotation(settings_get()->rotation & 3));

    ESP_ERROR_CHECK(lvgl_port_init());
    services_init();
    ESP_ERROR_CHECK(app_ui_init());
    ESP_ERROR_CHECK(lvgl_port_start());
    cmd_start_serial_rx();

    /* 等待首帧渲染落屏后柔和渐亮背光，消除开机硬闪 */
    vTaskDelay(pdMS_TO_TICKS(60));
    const uint8_t target_bl = settings_get()->brightness;
    for (int step = 1; step <= 10; step++) {
        uint8_t v = (uint8_t)((uint32_t)target_bl * (uint32_t)(step * step) / 100U);
        bsp_backlight_set(v);
        vTaskDelay(pdMS_TO_TICKS(16));
    }
    bsp_backlight_set(target_bl);
    ESP_LOGI(TAG, "应用 UI 已启动");

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
