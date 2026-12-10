/*
 * main_sim.c -- LVGL PC 仿真入口
 *
 * 与固件 app_main.c 的初始化顺序保持一致：
 *   板级 → 设置 → 屏 → LVGL → 服务层 → UI
 * 区别只有两点：
 *   1. 显示后端换成 LVGL 自带的 Windows GDI 驱动（不用 SDL、不用硬件）
 *   2. lv_tick 由主循环按真实时间推进，不靠 esp_timer
 *
 * UI 代码（components/ui）与业务服务（app_services/services.c）原样复用，
 * 不做任何修改。
 */
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>

#include "lvgl.h"

#include "app_ui.h"
#include "bsp.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "lcd.h"
#include "services.h"
#include "settings_store.h"
#include "sim_input.h"

static const char *TAG = "sim";

/* 窗口放大倍数：240x240 太小，放大 2.5 倍看像素细节 */
#define SIM_ZOOM 250

int main(void)
{
    /* 让 printf 立刻可见（重定向到文件时也能实时看日志） */
    setvbuf(stdout, NULL, _IONBF, 0);

    ESP_ERROR_CHECK(bsp_init());
    ESP_ERROR_CHECK(settings_store_init());
    ESP_ERROR_CHECK(lcd_init());
    ESP_ERROR_CHECK(lcd_set_rotation(settings_get()->rotation & 3));

    lv_init();

    lv_display_t *disp = lv_windows_create_display(
        L"机器嗅觉 UI 仿真 · 240x240",
        lcd_width(), lcd_height(),
        SIM_ZOOM,
        true,   /* 固定 DPI，不受系统缩放影响 */
        true);  /* simulator 模式：窗口不可缩放 */
    if (disp == NULL) {
        ESP_LOGE(TAG, "LVGL Windows 显示创建失败");
        return 1;
    }
    lv_display_set_default(disp);

    /* 只接键盘，不接鼠标：实机是 6 键操作，鼠标会绕过焦点环逻辑 */
    sim_buttons_attach_window(lv_windows_get_display_window_handle(disp));

    services_init();
    ESP_ERROR_CHECK(app_ui_init());
    if (getenv("SIM_PREVIEW_FAN") != NULL) {
        app_ui_preview_fan_page();
    }
    bsp_backlight_set(settings_get()->brightness);

    ESP_LOGI(TAG, "仿真已启动：A/D 左右，W 确认，S 返回");

    int64_t last_us = esp_timer_get_time();
    HWND hwnd = lv_windows_get_display_window_handle(disp);
    for (;;) {
        /* 关掉窗口就退出，不留后台进程 */
        if (!IsWindow(hwnd)) {
            break;
        }

        /* 按真实流逝时间推进 LVGL 时钟。
           LV_USE_OS=LV_OS_WINDOWS 时窗口消息在独立线程，
           所有 LVGL 调用都要包在 lv_lock/lv_unlock 里。 */
        lv_lock();
        const int64_t now_us = esp_timer_get_time();
        const int64_t delta_ms = (now_us - last_us) / 1000;
        if (delta_ms > 0) {
            lv_tick_inc((uint32_t)delta_ms);
            last_us += delta_ms * 1000;
        }

        lv_timer_handler();
        lv_unlock();
        Sleep(5);
    }
    return 0;
}