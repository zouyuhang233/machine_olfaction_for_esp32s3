#pragma once

/*
 * cloud_relay.h -- ESP32-S3 -> H5 中继服务器 WSS 同步客户端
 *
 * Wi-Fi 拿到 IP 且 NVS 已配置 relay token 后，自动建立 TLS WebSocket 长连接：
 *   - 1 Hz 上报与 BLE/串口一致的 BME690 + SCD41 JSON（自动入 MySQL 数据库）
 *   - 响应 H5 下发的 detect.start / detect.cancel 并上报真实采样 detect.session
 *   - 本机按键完成历史记录时也可主动同步到云端数据库
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t cloud_relay_init(void);

/* 写入中继配置到 NVS 并立即触发重连；host/path 为 NULL 时保留原值/默认值。 */
esp_err_t cloud_relay_set_config(const char *token, const char *host, uint16_t port, const char *path);

/* 通知 Wi-Fi 状态变化（连上立即尝试连接，断开立即释放 TLS 连接）。 */
void cloud_relay_on_wifi_changed(void);

/* 本机按键保存历史记录时同步上报一条 detect.session 到中继与数据库。 */
void cloud_relay_notify_local_session(float temp_c, float humi_pct, float press_hpa,
                                      float rs_kohm, bool has_co2, uint16_t co2_ppm,
                                      bool heat_stable);

bool cloud_relay_is_connected(void);
bool cloud_relay_has_token(void);
int cloud_relay_viewer_count(void);
void cloud_relay_status_json(char *out, size_t len);

#ifdef __cplusplus
}
#endif
