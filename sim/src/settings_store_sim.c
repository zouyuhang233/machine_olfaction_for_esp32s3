/*
 * settings_store_sim.c -- NVS 设置的 PC 实现
 *
 * 实机存 NVS 分区；仿真存一个二进制小文件 sim_settings.bin（放在运行目录），
 * 默认值与钳位规则逐条照抄固件 settings_store.c，保证 UI 行为一致。
 * 删掉这个文件即等价于"擦 NVS 恢复出厂"。
 */
#include "settings_store.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"

static const char *TAG = "settings_sim";
static const char *CFG_FILE = "sim_settings.bin";
static const uint32_t CFG_MAGIC = 0x53494D33u; /* "SIM3" */

static app_settings_t s_settings;

static void set_defaults(void)
{
    memset(&s_settings, 0, sizeof(s_settings));
    s_settings.wifi_enabled = false;
    s_settings.ble_enabled = false;
    s_settings.volume = 70;
    s_settings.voice_prompt = true;
    s_settings.brightness = 100;
    s_settings.rotation = 0;
    s_settings.light_theme = false;
    s_settings.menu_style = MENU_STYLE_CARDS;
    s_settings.fan_auto = true;
    s_settings.fan_speed = 50;
    s_settings.modbus_addr = 1;
    s_settings.modbus_baud = 115200;
    strncpy(s_settings.server, "mqtt://192.168.1.100", sizeof(s_settings.server) - 1);
}

static void clamp(void)
{
    if (s_settings.volume > 100) s_settings.volume = 100;
    if (s_settings.brightness < 10) s_settings.brightness = 10;
    if (s_settings.brightness > 100) s_settings.brightness = 100;
    s_settings.rotation &= 3;
    if (s_settings.menu_style >= MENU_STYLE_COUNT) s_settings.menu_style = MENU_STYLE_CARDS;
    if (s_settings.fan_speed > 100) s_settings.fan_speed = 100;
    if (s_settings.modbus_addr < 1) s_settings.modbus_addr = 1;
    if (s_settings.modbus_addr > 247) s_settings.modbus_addr = 247;
}

esp_err_t settings_store_init(void)
{
    set_defaults();

    FILE *f = fopen(CFG_FILE, "rb");
    if (f != NULL) {
        uint32_t magic = 0;
        app_settings_t loaded;
        if (fread(&magic, sizeof(magic), 1, f) == 1 && magic == CFG_MAGIC &&
            fread(&loaded, sizeof(loaded), 1, f) == 1) {
            s_settings = loaded;
            s_settings.server[sizeof(s_settings.server) - 1] = '\0';
            clamp();
            ESP_LOGI(TAG, "设置已加载: wifi=%d ble=%d vol=%d rot=%d",
                     s_settings.wifi_enabled, s_settings.ble_enabled,
                     s_settings.volume, s_settings.rotation);
        }
        fclose(f);
    } else {
        ESP_LOGI(TAG, "无配置文件，使用默认值（%s）", CFG_FILE);
    }
    return ESP_OK;
}

app_settings_t *settings_get(void)
{
    return &s_settings;
}

esp_err_t settings_save(void)
{
    FILE *f = fopen(CFG_FILE, "wb");
    if (f == NULL) {
        ESP_LOGE(TAG, "保存设置失败：无法写 %s", CFG_FILE);
        return ESP_FAIL;
    }
    fwrite(&CFG_MAGIC, sizeof(CFG_MAGIC), 1, f);
    fwrite(&s_settings, sizeof(s_settings), 1, f);
    fclose(f);
    return ESP_OK;
}

void settings_reset_defaults(void)
{
    set_defaults();
    settings_save();
}