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
#include "buttons.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "lcd.h"
#include "services.h"
#include "settings_store.h"
#include "sim_input.h"

static const char *TAG = "sim";

/* 窗口放大倍数：240x240 太小，放大 2.5 倍看像素细节 */
#define SIM_ZOOM 250

static bool dump_window_bmp(HWND hwnd, const char *path)
{
    RECT rc;
    if (!GetClientRect(hwnd, &rc)) return false;
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return false;

    HDC hdc_win = GetDC(hwnd);
    HDC hdc_mem = CreateCompatibleDC(hdc_win);
    HBITMAP hbmp = CreateCompatibleBitmap(hdc_win, w, h);
    HGDIOBJ old = SelectObject(hdc_mem, hbmp);
    PrintWindow(hwnd, hdc_mem, 3);

    BITMAPINFOHEADER bi;
    memset(&bi, 0, sizeof(bi));
    bi.biSize = sizeof(bi);
    bi.biWidth = w;
    bi.biHeight = h; /* bottom-up BMP */
    bi.biPlanes = 1;
    bi.biBitCount = 24;
    bi.biCompression = BI_RGB;

    int stride = ((w * 3 + 3) & ~3);
    size_t img_size = (size_t)stride * (size_t)h;
    unsigned char *pixels = (unsigned char *)malloc(img_size);
    bool ok = false;
    if (pixels != NULL) {
        GetDIBits(hdc_mem, hbmp, 0, h, pixels, (BITMAPINFO *)&bi, DIB_RGB_COLORS);
        FILE *fp = fopen(path, "wb");
        if (fp != NULL) {
            BITMAPFILEHEADER fh;
            memset(&fh, 0, sizeof(fh));
            fh.bfType = 0x4D42;
            fh.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
            fh.bfSize = fh.bfOffBits + (DWORD)img_size;
            fwrite(&fh, 1, sizeof(fh), fp);
            fwrite(&bi, 1, sizeof(bi), fp);
            fwrite(pixels, 1, img_size, fp);
            fclose(fp);
            ok = true;
        }
        free(pixels);
    }

    SelectObject(hdc_mem, old);
    DeleteObject(hbmp);
    DeleteDC(hdc_mem);
    ReleaseDC(hwnd, hdc_win);
    return ok;
}

typedef struct {
    int wait_ms;
    int key; /* -1 = no key */
    const char *save_name;
} dump_step_t;

static void pump_lvgl(int ms, int64_t *last_us)
{
    const int64_t end_us = esp_timer_get_time() + (int64_t)ms * 1000LL;
    while (esp_timer_get_time() < end_us) {
        lv_lock();
        const int64_t now_us = esp_timer_get_time();
        const int64_t delta_ms = (now_us - *last_us) / 1000;
        if (delta_ms > 0) {
            lv_tick_inc((uint32_t)delta_ms);
            *last_us += delta_ms * 1000;
        }
        lv_timer_handler();
        lv_unlock();
        Sleep(5);
    }
}

/* 定向验收场景：直接跳到 Wi-Fi 页 / 系统页的深浅两套主题并截图，
 * 用于核对中文热点名降级显示与系统页布局。 */
void app_ui_sim_show_screen(int id); /* 仅仿真器可用的钩子（app_ui.c 内实现） */
void app_ui_sim_set_menu_style(int style);

static void dump_named(HWND hwnd, const char *dir, const char *name)
{
    char path[512];
    snprintf(path, sizeof(path), "%s\\%s", dir, name);
    dump_window_bmp(hwnd, path);
}

static void run_screen_dump(HWND hwnd, const char *dir, int64_t *last_us)
{
    /* 屏幕编号与 app_ui.c 的 ui_screen_id_t 一致 */
    static const struct {
        int screen;
        const char *name;
    } shots[] = {
        {8,  "wifi_dark.bmp"},      /* SCR_NETWORK_DARK */
        {9,  "wifi_light.bmp"},     /* SCR_NETWORK_LIGHT */
        {16, "system_dark.bmp"},    /* SCR_SYSTEM_DARK */
        {17, "system_light.bmp"},   /* SCR_SYSTEM_LIGHT */
    };

    pump_lvgl(1600, last_us);
    for (size_t i = 0; i < sizeof(shots) / sizeof(shots[0]); ++i) {
        app_ui_sim_show_screen(shots[i].screen);
        pump_lvgl(800, last_us);
        if (i == 0) {
            /* 焦点默认在 WifiSwitch 上：先开 Wi-Fi，才能看到 SSID/降级文案 */
            /* 设置会持久化，先确认当前是关的再翻，避免把已开的又关掉 */
            if (!net_wifi_enabled()) {
                buttons_inject(BTN_OK);
                pump_lvgl(2200, last_us);
            }
            pump_lvgl(2200, last_us);
            pump_lvgl(700, last_us);
        }
        dump_named(hwnd, dir, shots[i].name);
    }

    /* 系统页「恢复默认」确认框（浅色） */
    app_ui_sim_show_screen(17);
    pump_lvgl(500, last_us);
    buttons_inject(BTN_RIGHT);
    pump_lvgl(350, last_us);
    buttons_inject(BTN_RIGHT);
    pump_lvgl(350, last_us);
    buttons_inject(BTN_OK);
    pump_lvgl(650, last_us);
    dump_named(hwnd, dir, "system_confirm.bmp");

    ESP_LOGI(TAG, "定向截屏完成：%s", dir);
}

static void run_menus_dump(HWND hwnd, const char *dir, int64_t *last_us)
{
    pump_lvgl(1700, last_us);

    /* 方案 C（默认）：深色第 1 页 & 翻到第 2 页 + 浅色第 1 页 */
    app_ui_sim_set_menu_style(0);
    app_ui_sim_show_screen(4); /* SCR_MENU_DARK */
    pump_lvgl(550, last_us);
    dump_named(hwnd, dir, "01_menu_c_dark_p1.bmp");

    for (int k = 0; k < 4; ++k) {
        buttons_inject(BTN_RIGHT);
        pump_lvgl(240, last_us);
    }
    pump_lvgl(450, last_us);
    dump_named(hwnd, dir, "02_menu_c_dark_p2.bmp");

    app_ui_sim_show_screen(5); /* SCR_MENU_LIGHT */
    pump_lvgl(550, last_us);
    dump_named(hwnd, dir, "03_menu_c_light_p1.bmp");

    /* 方案 A（轮播）：深色（默认项 + 切到风扇） + 浅色 */
    app_ui_sim_set_menu_style(1);
    app_ui_sim_show_screen(4);
    pump_lvgl(550, last_us);
    dump_named(hwnd, dir, "04_menu_a_dark.bmp");

    buttons_inject(BTN_RIGHT);
    pump_lvgl(350, last_us);
    dump_named(hwnd, dir, "05_menu_a_dark_fan.bmp");

    app_ui_sim_show_screen(5);
    pump_lvgl(550, last_us);
    dump_named(hwnd, dir, "06_menu_a_light.bmp");

    /* 方案 B（列表）：深色 + 浅色 */
    app_ui_sim_set_menu_style(2);
    app_ui_sim_show_screen(4);
    pump_lvgl(550, last_us);
    dump_named(hwnd, dir, "07_menu_b_dark.bmp");

    app_ui_sim_show_screen(5);
    pump_lvgl(550, last_us);
    dump_named(hwnd, dir, "08_menu_b_light.bmp");

    /* 显示设置页（深色焦点在菜单风格行 + 浅色切换菜单风格并显示 Toast） */
    app_ui_sim_set_menu_style(0);
    app_ui_sim_show_screen(14); /* SCR_DISPLAY_DARK */
    pump_lvgl(500, last_us);
    buttons_inject(BTN_RIGHT);
    pump_lvgl(350, last_us);
    dump_named(hwnd, dir, "09_display_dark.bmp");

    app_ui_sim_show_screen(15); /* SCR_DISPLAY_LIGHT */
    pump_lvgl(500, last_us);
    buttons_inject(BTN_RIGHT);
    pump_lvgl(350, last_us);
    buttons_inject(BTN_OK);
    pump_lvgl(450, last_us);
    dump_named(hwnd, dir, "10_display_light_toast.bmp");

    ESP_LOGI(TAG, "全菜单与显示设置截屏完成：%s", dir);
}

static void run_auto_dump(HWND hwnd, const char *dir, int64_t *last_us)
{
    static const dump_step_t steps[] = {
        {1700, -1,        "01_home.bmp"},
        {500,  BTN_RIGHT, NULL},
        {2400, -1,        "02_monitor.bmp"},
        {500,  BTN_LEFT,  NULL},
        {600,  BTN_OK,    NULL},
        {900,  -1,        "03_detection.bmp"},
        {500,  BTN_OK,    NULL},
        {800,  -1,        "04_result.bmp"},
        {500,  BTN_OK,    NULL},
        {650,  -1,        "05_menu_dark.bmp"},
        /* 0: 传感器 */
        {500,  BTN_OK,    NULL},
        {700,  -1,        "06_sensor_dark.bmp"},
        {500,  BTN_BACK,  NULL},
        /* 1: 网络 */
        {550,  BTN_RIGHT, NULL},
        {300,  BTN_OK,    NULL},
        {700,  -1,        "07_network_dark.bmp"},
        {500,  BTN_BACK,  NULL},
        /* 2: 蓝牙 */
        {550,  BTN_RIGHT, NULL},
        {300,  BTN_OK,    NULL},
        {700,  -1,        "08_ble_dark.bmp"},
        {500,  BTN_BACK,  NULL},
        /* 3: 声音 */
        {550,  BTN_RIGHT, NULL},
        {300,  BTN_OK,    NULL},
        {700,  -1,        "09_audio_dark.bmp"},
        {500,  BTN_BACK,  NULL},
        /* 4: 显示 -> 暗色 -> 切浅色 */
        {550,  BTN_RIGHT, NULL},
        {300,  BTN_OK,    NULL},
        {700,  -1,        "10_display_dark.bmp"},
        {500,  BTN_OK,    NULL},
        {700,  -1,        "11_display_light.bmp"},
        {500,  BTN_BACK,  NULL},
        {600,  -1,        "12_menu_light.bmp"},
        /* 5: 风扇 (浅色) */
        {500,  BTN_RIGHT, NULL},
        {300,  BTN_OK,    NULL},
        {700,  -1,        "13_fan_light.bmp"},
        {500,  BTN_BACK,  NULL},
        /* 6: 系统 (浅色) -> 恢复默认弹窗 */
        {550,  BTN_RIGHT, NULL},
        {300,  BTN_OK,    NULL},
        {700,  -1,        "14_system_light.bmp"},
        {350,  BTN_RIGHT, NULL},
        {350,  BTN_RIGHT, NULL},
        {350,  BTN_OK,    NULL},
        {600,  -1,        "15_reset_confirm.bmp"},
        {450,  BTN_BACK,  NULL},
        {550,  BTN_BACK,  NULL},
        /* 7: 历史记录 (浅色菜单下打开!) */
        {550,  BTN_RIGHT, NULL},
        {300,  BTN_OK,    NULL},
        {600,  -1,        "16_history_light.bmp"},
    };

    for (size_t i = 0; i < sizeof(steps) / sizeof(steps[0]); ++i) {
        if (steps[i].key >= 0) {
            buttons_inject((button_id_t)steps[i].key);
        }
        pump_lvgl(steps[i].wait_ms, last_us);
        if (steps[i].save_name != NULL) {
            char path[512];
            snprintf(path, sizeof(path), "%s\\%s", dir, steps[i].save_name);
            dump_window_bmp(hwnd, path);
        }
    }
    ESP_LOGI(TAG, "自动巡检截屏完成：%s", dir);
}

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
    const char *dump_dir = getenv("SIM_DUMP_DIR");
    if (dump_dir != NULL && dump_dir[0] != '\0') {
        const char *scenario = getenv("SIM_DUMP_SCENARIO");
        if (scenario != NULL && strcmp(scenario, "screens") == 0) {
            run_screen_dump(hwnd, dump_dir, &last_us);
        } else if (scenario != NULL && strcmp(scenario, "menus") == 0) {
            run_menus_dump(hwnd, dump_dir, &last_us);
        } else {
            run_auto_dump(hwnd, dump_dir, &last_us);
        }
        return 0;
    }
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
