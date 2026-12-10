/*
 * esp_mac.h -- PC 仿真垫片
 *
 * services_device_id() 用 MAC 生成设备号。仿真给一个固定 MAC，
 * 保证每次运行的设备 ID 一致，方便截图对照。
 */
#pragma once

#include <stdint.h>
#include <string.h>

#include "esp_err.h"

typedef enum {
    ESP_MAC_WIFI_STA = 0,
    ESP_MAC_WIFI_SOFTAP,
    ESP_MAC_BT,
    ESP_MAC_ETH,
} esp_mac_type_t;

static inline esp_err_t esp_read_mac(uint8_t *mac, esp_mac_type_t type)
{
    (void)type;
    if (mac == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    const uint8_t fake[6] = {0x02, 0x53, 0x49, 0x4D, 0x00, 0x01};
    memcpy(mac, fake, 6);
    return ESP_OK;
}