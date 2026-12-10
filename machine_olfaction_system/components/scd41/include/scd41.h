/*
 * scd41.h -- SCD40/SCD41 NDIR CO₂ 驱动（预留，未实机验证）
 *
 * 接线：3.3V / GND / SDA=GPIO8 / SCL=GPIO18，I²C 地址 0x62。
 * 本驱动只使用周期测量和原始数据读取；没有接传感器时不会伪造数据。
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool present;
    bool running;
    bool valid;
    uint16_t co2_ppm;
    float temperature_c;
    float humidity_pct;
    uint32_t sample_count;
    int64_t timestamp_us;
    esp_err_t last_error;
} scd41_data_t;

/** 探测 0x62 并验证串口号 CRC；未接返回 ESP_ERR_NOT_FOUND。 */
esp_err_t scd41_probe(void);

/** 启动周期测量；成功后约 5 s 出第一组数据。 */
esp_err_t scd41_start(void);

/** 非阻塞轮询：未到 5 s 或数据未就绪时返回 ESP_ERR_NOT_FINISHED。 */
esp_err_t scd41_poll(void);

/** 线程安全地复制缓存。 */
void scd41_get(scd41_data_t *out);

bool scd41_present(void);
const char *scd41_status_text(void);

#ifdef __cplusplus
}
#endif
