/*
 * app_settings.h -- 可持久化的应用设置
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MENU_STYLE_CARDS = 0,     /* 方案 C（默认）：紧凑 2x2 双页大卡片 */
    MENU_STYLE_CAROUSEL = 1,  /* 方案 A：焦点大卡横滑轮播 */
    MENU_STYLE_LIST = 2,      /* 方案 B：iOS 设置风彩色图标状态列表 */
    MENU_STYLE_COUNT = 3,
} menu_style_t;

typedef enum {
    HEATER_PROFILE_TM_4STEP = 0,  /* 默认：4 步温度调制 200/260/320/380°C × 150ms (1.0s/帧) */
    HEATER_PROFILE_TM_6STEP = 1,  /* 精细：6 步温度调制 180/220/260/300/340/380°C × 150ms (1.5s/帧) */
    HEATER_PROFILE_FIXED_300 = 2, /* 单点对照：300°C × 100ms (1.0s/帧) */
    HEATER_PROFILE_COUNT = 3,
} heater_profile_id_t;

typedef struct {
    bool wifi_enabled;
    bool ble_enabled;
    uint8_t volume;         /* 0..100 */
    bool voice_prompt;
    uint8_t brightness;     /* 10..100，背光 PWM */
    uint8_t rotation;       /* 0..3 */
    bool light_theme;       /* false=暗色，true=浅色 */
    uint8_t menu_style;     /* menu_style_t，默认 MENU_STYLE_CARDS (C) */
    uint8_t heater_profile; /* heater_profile_id_t，默认 HEATER_PROFILE_TM_4STEP */
    bool fan_auto;          /* 自动随检测状态调速 */
    uint8_t fan_speed;      /* 手动风扇转速 0..100 */
    uint8_t modbus_addr;    /* 1..247 */
    uint32_t modbus_baud;   /* 9600..115200 */
    char server[64];        /* MQTT / HTTP 服务器地址 */
} app_settings_t;

#ifdef __cplusplus
}
#endif
