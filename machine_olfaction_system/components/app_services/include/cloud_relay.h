#pragma once

/*
 * cloud_relay.h -- ESP32-S3 <-> H5/官网中继服务器 WSS 双向同步客户端
 *
 * Wi-Fi 拿到 IP 且 NVS 已配置 relay token 后，自动建立 TLS WebSocket 长连接：
 *   - 1 Hz 上报 BME690 + SCD41 JSON（自动入 MySQL 数据库并广播给所有网页端/H5端）
 *   - 双向实时嗅觉扫描联动：
 *       * 单片机按键触发检测 -> 立即广播 detect.started / detect.progress / detect.session / detect.cancelled
 *       * 官网 3D / H5 下发 detect.start / detect.cancel -> 唤醒并驱动单片机真实检测流程，同步广播全部进度与真实结果
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CLOUD_DETECT_CMD_NONE = 0,
    CLOUD_DETECT_CMD_START,
    CLOUD_DETECT_CMD_CANCEL,
} cloud_detect_cmd_t;

typedef struct {
    cloud_detect_cmd_t cmd;
    uint32_t duration_ms;
    char origin[16];
} cloud_detect_req_t;

esp_err_t cloud_relay_init(void);

/* 写入中继配置到 NVS 并立即触发重连；host/path 为 NULL 时保留原值/默认值。 */
esp_err_t cloud_relay_set_config(const char *token, const char *host, uint16_t port, const char *path);

/* 通知 Wi-Fi 状态变化（连上立即尝试连接，断开立即释放 TLS 连接）。 */
void cloud_relay_on_wifi_changed(void);

/* UI 主循环轮询来自网页端/H5端的远程扫描启动或取消请求（消费即清空）。 */
bool cloud_relay_poll_detect_req(cloud_detect_req_t *out);

/* 通知云端与所有在线端：嗅觉扫描已开始（emit_started=false 时仅同步本地采样状态，不重复发 started）。 */
void cloud_relay_notify_detect_start(uint32_t duration_ms, const char *origin, bool emit_started);

/* 通知云端与所有在线端：嗅觉扫描已完成，汇总检测期间多帧均值并广播 detect.session。 */
void cloud_relay_notify_detect_finish(uint32_t duration_ms, const char *origin);

/* 通知云端与所有在线端：嗅觉扫描已取消。 */
void cloud_relay_notify_detect_cancel(const char *origin);

/* 兼容旧接口：单帧保存上报（当前由 notify_detect_finish 统一接管）。 */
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
