#pragma once

/*
 * wifi_station.h -- ESP32-S3 Wi-Fi STA 配网与连接管理
 *
 * 凭据持久化在 NVS（wifi_cfg），开机自动按上次凭据重连；
 * 同时为命令层（BLE/串口上位机）、屏幕 UI 与云端 WSS 中继提供统一状态。
 */
#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t wifi_station_init(void);
esp_err_t wifi_station_apply(const char *ssid, const char *pass);
esp_err_t wifi_station_set_enabled(bool enabled);

bool wifi_station_is_connected(void);
bool wifi_station_is_ready(void);
const char *wifi_station_ssid(void);
const char *wifi_station_ip(void);
int wifi_station_rssi(void);

void wifi_station_status_json(char *out, size_t len);
void wifi_station_set_status_cb(void (*cb)(void));

#ifdef __cplusplus
}
#endif
